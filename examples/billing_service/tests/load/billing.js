// billing_service under load, end to end: players deposit through the fake payment providers
// (tests/psp_emulator), which approve or decline by webhook; some then withdraw, staff approve, the
// provider pays out by webhook; the ledger must have booked each step. Each iteration is one fresh
// player and one flow; the README has the flows and how to read the summary.
//
//   k6 run -e PUBLIC_KEY=... -e ADMIN_KEY=... -e LEDGER_PUBLIC_KEY=... -e RATE=20 -e DURATION=3m billing.js
//
// What it measures, besides each request's latency (http_req_duration{op:...}):
//   deposit_settled_ms     the deposit request until billing shows it approved (the provider's webhooks
//                          went through billing; the PSP emulator waits ~0.3–0.8 s before its first one)
//   withdrawal_settled_ms  the staff approval until billing shows the payout paid
//   ledger_settled_ms      billing's final status until the ledger's balance shows it (billing's
//                          at-least-once posting reached the ledger)
import http from 'k6/http';
import { check, sleep } from 'k6';
import { Trend, Counter } from 'k6/metrics';
import crypto from 'k6/crypto';

const PUBLIC_URL = __ENV.PUBLIC_URL || 'http://billing-service.billing.svc.cluster.local:9280';
const ADMIN_URL = __ENV.ADMIN_URL || 'http://billing-service.billing.svc.cluster.local:9281';
const LEDGER_URL = __ENV.LEDGER_PUBLIC_URL || 'http://ledger-service.ledger.svc.cluster.local:9180';
const PSP_EMULATOR_URL = __ENV.PSP_EMULATOR_URL || 'http://psp-emulator.billing.svc.cluster.local:9300';
const RATE = Number(__ENV.RATE || 10); // flows (players) per second at the plateau
const DURATION = __ENV.DURATION || '3m';
const RAMP = __ENV.RAMP || '30s';
const P99_MS = Number(__ENV.P99_MS || 1000); // a request over a second is critically bad
const SETTLE_P99_MS = Number(__ENV.SETTLE_P99_MS || 5000); // a payment's webhooks, end to end
const SETTLE_TIMEOUT_MS = Number(__ENV.SETTLE_TIMEOUT_MS || 30000);
const POLL_MS = Number(__ENV.POLL_MS || 250);
const WITHDRAW_PERCENT = Number(__ENV.WITHDRAW_PERCENT || 50); // of approved deposits whose PSP pays out
const DECLINE_PERCENT = Number(__ENV.DECLINE_PERCENT || 5); // the PSP emulator's behaviour.decline_percent
const LOG_FAILURES = Number(__ENV.LOG_FAILURES || 20); // per VU

const publicHeaders = { 'content-type': 'application/json', 'x-auth-token': __ENV.PUBLIC_KEY };
const adminHeaders = { 'content-type': 'application/json', 'x-auth-token': __ENV.ADMIN_KEY };
const ledgerHeaders = { 'x-api-key': __ENV.LEDGER_PUBLIC_KEY };

// --- the wire's numbers ----------------------------------------------------------------------

const USD = { money_type_id: 1, currency_id: 840 };
// TransactionType: a payment's latest row
const T = {
  DEPOSIT_REQUESTED: 1, DEPOSIT_REQUEST_FAILED: 2, DEPOSIT_LINK: 3, DEPOSIT_LINK_FAILED: 4, DEPOSIT_APPROVED: 5,
  DEPOSIT_QUEUED: 6, DEPOSIT_DECLINED: 7, DEPOSIT_CONVERSION_FAILED: 8,
  WITHDRAWAL_REQUESTED: 9, WITHDRAWAL_REQUEST_FAILED: 10, WITHDRAWAL_APPROVED_BY_PRM: 11,
  WITHDRAWAL_PSP_ACCEPTED: 14, WITHDRAWAL_PAID: 16, WITHDRAWAL_DECLINED: 17, WITHDRAWAL_QUEUED: 21,
  DEPOSIT_LINK_EXPIRED: 28, DEPOSIT_AWAIT_FIAT_SENT: 30, DEPOSIT_AWAIT_FIAT_RECEIVED: 31,
};
const DEPOSIT_FINAL = [T.DEPOSIT_APPROVED, T.DEPOSIT_DECLINED, T.DEPOSIT_REQUEST_FAILED, T.DEPOSIT_LINK_EXPIRED, T.DEPOSIT_LINK_FAILED, T.DEPOSIT_CONVERSION_FAILED];
const WITHDRAWAL_FINAL = [T.WITHDRAWAL_PAID, T.WITHDRAWAL_DECLINED, T.WITHDRAWAL_REQUEST_FAILED];
const PLAYER_AVAILABLE = 1, PLAYER_PENDING_WITHDRAWAL = 4; // the ledger's AccountType

// --- the flows: one per emulated PSP variant ---------------------------------------------------
//
// Deposits are in USD (billing converts to the PSP's currency), within the seeded hints of (psp, USD)
// (db/billing/migrations, plus tests/load/seed.sql for Payplace). Payplace amounts are whole dollars
// times two, so their UAH amount (41.50 a dollar) is whole: Payplace's webhooks carry major units, which
// billing truncates. A payout is a whole step of the PSP's withdrawal_steps.

const PSPS = {
  p2pay: { id: 9, weight: 15, deposit: [1100, 20000], step: 100 },
  payplay: { id: 16, weight: 15, deposit: [4000, 20000], step: 100, payout: 2000 },
  fourbill_pix: { id: 13, weight: 15, deposit: [2000, 20000], step: 100, payout: 1000 },
  fourbill_mercado_pago: { id: 17, weight: 10, deposit: [4000, 20000], step: 100, payout: 2000 },
  payplace_iban: { id: 18, weight: 15, deposit: [4000, 20000], step: 200, payout: 2000 },
  payplace_wallet: { id: 20, weight: 10, deposit: [1000, 20000], step: 200 },
};
const ONLY = (__ENV.PSPS || '').split(',').filter(Boolean); // e.g. PSPS=p2pay,payplay
const FLOWS = Object.entries(PSPS).filter(([name]) => ONLY.length === 0 || ONLY.includes(name));
const TOTAL_WEIGHT = FLOWS.reduce((sum, [, psp]) => sum + psp.weight, 0);

const OPS = ['POST /deposits', 'GET /transactions', 'POST /withdrawals', 'POST /withdrawals/approve', 'GET ledger /balances'];

const depositSettled = new Trend('deposit_settled_ms', true);
const withdrawalSettled = new Trend('withdrawal_settled_ms', true);
const ledgerSettled = new Trend('ledger_settled_ms', true);
const flows = new Counter('flows');

const thresholds = {
  checks: ['rate>0.99'],
  http_req_duration: [`p(99)<${P99_MS}`],
  deposit_settled_ms: [`p(99)<${SETTLE_P99_MS}`],
  withdrawal_settled_ms: [`p(99)<${SETTLE_P99_MS}`],
  ledger_settled_ms: [`p(99)<${SETTLE_P99_MS}`],
};
for (const op of OPS) {
  thresholds[`http_req_duration{op:${op}}`] = [`p(99)<${P99_MS}`];
}

export const options = {
  scenarios: {
    flows: {
      executor: 'ramping-arrival-rate',
      startRate: 1,
      timeUnit: '1s',
      // A flow waits for webhooks (seconds), so many VUs are in flight at once.
      preAllocatedVUs: Number(__ENV.VUS || Math.max(10, RATE * 6)),
      maxVUs: Number(__ENV.MAX_VUS || Math.max(50, RATE * 30)),
      stages: [
        { duration: RAMP, target: RATE },
        { duration: DURATION, target: RATE },
        { duration: RAMP, target: 0 },
      ],
      gracefulStop: '60s',
    },
  },
  thresholds,
  summaryTrendStats: ['avg', 'med', 'p(95)', 'p(99)', 'max'],
};

// --- helpers ----------------------------------------------------------------------------------

class FlowAborted extends Error {}

const between = (lo, hi, step = 1) => lo + step * Math.floor(Math.random() * (Math.floor((hi - lo) / step) + 1));
// Players from a range of a trillion ids, so two iterations never share one.
const newPlayer = () => 1000000000000 + Math.floor(Math.random() * 1000000000000);
const digits = (n, length) => String(n % (10 ** length)).padStart(length, '0');

function pickFlow() {
  let roll = Math.random() * TOTAL_WEIGHT;
  for (const [name, psp] of FLOWS) {
    roll -= psp.weight;
    if (roll < 0) return [name, psp];
  }
  return FLOWS[FLOWS.length - 1];
}

// The PSP emulator's rule (psp_emulator/psp_emulator/outcome.py): md5 of the payment's id, its first 8 hex digits, mod 100.
const declined = id => parseInt(crypto.md5(id, 'hex').slice(0, 8), 16) % 100 < DECLINE_PERCENT;

let failuresLogged = 0;
function fail(what, request, res) {
  if (failuresLogged < LOG_FAILURES) {
    failuresLogged++;
    console.error(`FAILED ${what}\n  request: ${request}\n  answer: ${res ? `${res.status} ${String(res.body).slice(0, 1500)}` : '-'}`);
  }
  throw new FlowAborted(what);
}

function call(op, method, url, body, headers, expected = 200) {
  const payload = body === null ? null : JSON.stringify(body);
  const res = http.request(method, url, payload, { headers, tags: { op, name: op } });
  const name = `${op} → ${expected}`;
  if (!check(res, { [name]: r => r.status === expected }, { op })) {
    fail(name, `${method} ${url} ${payload || ''}`, res);
  }
  return res;
}

// Polls billing until the payment's latest row is one of `final`; answers [row type, ms waited].
function settle(uuid, final, started) {
  const deadline = started + SETTLE_TIMEOUT_MS;
  for (;;) {
    const res = call('GET /transactions', 'GET', `${PUBLIC_URL}/transactions/${uuid}`, null, publicHeaders);
    const type = res.json('type_id');
    if (final.includes(type)) return [type, Date.now() - started];
    if (Date.now() > deadline) {
      check(null, { 'payment settled in time': () => false });
      fail(`payment ${uuid} still at type ${type} after ${SETTLE_TIMEOUT_MS} ms`, uuid, res);
    }
    sleep(POLL_MS / 1000);
  }
}

function balances(player) {
  const res = call('GET ledger /balances', 'GET', `${LEDGER_URL}/players/${player}/balances`, null, ledgerHeaders);
  const usd = type => (res.json('accounts') || [])
    .filter(a => a.type_id === type && a.money_type_id === USD.money_type_id && a.currency_id === USD.currency_id)
    .reduce((sum, a) => sum + a.balance, 0);
  return { available: usd(PLAYER_AVAILABLE), pending: usd(PLAYER_PENDING_WITHDRAWAL) };
}

// Polls the ledger until `holds(balance)`; billing's posting is at least once, delivered after its commit.
function ledgerShows(player, what, holds) {
  const started = Date.now();
  for (;;) {
    const balance = balances(player);
    if (holds(balance)) {
      ledgerSettled.add(Date.now() - started);
      check(balance, { [`ledger: ${what}`]: () => true });
      return balance;
    }
    if (Date.now() - started > SETTLE_TIMEOUT_MS) {
      check(balance, { [`ledger: ${what}`]: () => false });
      fail(`ledger never showed ${what} for player ${player}: ${JSON.stringify(balance)}`, player, null);
    }
    sleep(POLL_MS / 1000);
  }
}

// --- one flow -----------------------------------------------------------------------------------

function deposit(player, name, psp) {
  const amount = between(psp.deposit[0], psp.deposit[1], psp.step);
  const body = { funds: Object.assign({}, USD, { amount }), psp_id: psp.id, customer_ip: '203.0.113.7' };
  if (name.startsWith('fourbill')) {
    body.document_id = digits(player, 11);
    body.first_name = 'Load';
    body.last_name = `Player${player}`;
    body.email = `player${player}@load.test`;
  }
  if (name === 'payplace_wallet') body.platform = Math.random() < 0.5 ? 'ios' : 'android';

  const started = Date.now();
  const res = call('POST /deposits', 'POST', `${PUBLIC_URL}/players/${player}/deposits`, body, publicHeaders);
  const uuid = res.json('transaction_uuid');
  const url = res.json('url') || '';
  // The PSP emulator's payment link says how it will end (outcome=approved|declined).
  const willDecline = url.includes('outcome=declined');
  if (willDecline && name === 'payplay') {
    return null; // a declined top-up stays open in billing (billing's port has no top-up decline)
  }
  const [type, ms] = settle(uuid, DEPOSIT_FINAL, started);
  const expected = willDecline ? T.DEPOSIT_DECLINED : T.DEPOSIT_APPROVED;
  if (!check(type, { [`${name} deposit → ${willDecline ? 'declined' : 'approved'}`]: t => t === expected })) {
    fail(`${name} deposit ${uuid} ended at type ${type}, expected ${expected}`, JSON.stringify(body), res);
  }
  if (willDecline) return null;
  depositSettled.add(ms);
  // Billing's credit reaches the ledger after its commit (at least once): every approved deposit must show.
  ledgerShows(player, 'deposit credited', b => b.available > 0);
  return { uuid, amount };
}

function withdraw(player, name, psp) {
  const body = { funds: Object.assign({}, USD, { amount: psp.payout }), psp_id: psp.id, customer_ip: '203.0.113.7' };
  if (name === 'payplay') body.crypto_wallet = `T${digits(player, 12)}LoadTestWallet00000000`;
  if (name.startsWith('fourbill')) {
    body.document_id = digits(player, 11);
    body.card_holder_name = `Load Player${player}`;
  }
  if (name === 'fourbill_pix') body.pix = digits(player, 11);
  if (name === 'payplace_iban') {
    body.iban = ukrainianIban(player);
    body.card_holder_name = `Load Player${player}`;
  }

  const res = call('POST /withdrawals', 'POST', `${PUBLIC_URL}/players/${player}/withdrawals`, body, publicHeaders);
  const uuid = res.json('uuid');
  ledgerShows(player, 'withdrawal held', b => b.pending >= psp.payout);

  const started = Date.now();
  call('POST /withdrawals/approve', 'POST', `${ADMIN_URL}/withdrawals/approve`,
    { withdrawal_request_uuid: uuid, comment: 'load test', customer_ip: '203.0.113.8' }, adminHeaders);
  const [type, ms] = settle(uuid, WITHDRAWAL_FINAL, started);
  const willDecline = declined(uuid);
  const expected = willDecline ? T.WITHDRAWAL_DECLINED : T.WITHDRAWAL_PAID;
  if (!check(type, { [`${name} payout → ${willDecline ? 'declined' : 'paid'}`]: t => t === expected })) {
    fail(`${name} payout ${uuid} ended at type ${type}, expected ${expected}`, JSON.stringify(body), res);
  }
  withdrawalSettled.add(ms);
  ledgerShows(player, willDecline ? 'payout returned' : 'payout paid', b => b.pending === 0);
}

// A valid UA IBAN (mod 97) for a player: UA, check digits, a bank code, 19 digits.
function ukrainianIban(player) {
  const bban = '322313' + digits(player, 19);
  let rest = 0;
  for (const ch of bban + '301000') rest = (rest * 10 + Number(ch)) % 97;
  return `UA${String(98 - rest).padStart(2, '0')}${bban}`;
}

export default function () {
  const [name, psp] = pickFlow();
  const player = newPlayer();
  flows.add(1, { flow: name });
  try {
    const deposited = deposit(player, name, psp);
    if (deposited && psp.payout && Math.random() * 100 < WITHDRAW_PERCENT && deposited.amount >= psp.payout * 2) {
      withdraw(player, name, psp);
    }
  } catch (e) {
    if (!(e instanceof FlowAborted)) throw e;
  }
}

export function setup() {
  call('GET /health', 'GET', `${PUBLIC_URL}/health`, null, {});
  const stats = http.get(`${PSP_EMULATOR_URL}/health`);
  if (stats.status !== 200) throw new Error(`the PSP emulator at ${PSP_EMULATOR_URL} doesn't answer`);
}

// What the providers saw: billing's calls, its answers to their webhooks, the events account_service got.
export function teardown() {
  sleep(5); // the last flows' repeated webhooks
  const res = http.get(`${PSP_EMULATOR_URL}/stats`);
  console.log(`PSP emulator stats: ${res.body}`);
}
