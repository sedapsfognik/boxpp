// Every ledger operation under load: each iteration runs one flow, a chain of the postings that
// depend on each other (a withdrawal needs a deposit, a bonus a reserved deposit, a table a buy-in),
// for fresh players with fresh transactions and keys. The flows port scripts/story.sh and
// docs/examples/story.py; the README has the table of flows, operations and endpoints.
//
//   k6 run -e ADMIN_KEY=... -e PUBLIC_KEY=... -e RATE=50 -e DURATION=3m operations.js
//
// Every request is tagged with its operation (`op`), so the end-of-test summary gives each
// operation's latency (http_req_duration{op:...}) and request count (http_reqs{op:...}, whose
// threshold count>0 fails a run that missed an operation). Each posting has one check, named
// "<endpoint> → <expected result>": 207 and the receipt's result as expected.
import http from 'k6/http';
import { check } from 'k6';
import exec from 'k6/execution';

const ADMIN_URL = __ENV.ADMIN_URL || 'http://ledger-service.ledger.svc.cluster.local:9181';
const PUBLIC_URL = __ENV.PUBLIC_URL || 'http://ledger-service.ledger.svc.cluster.local:9180';
const RATE = Number(__ENV.RATE || 50);
const DURATION = __ENV.DURATION || '3m';
const RAMP = __ENV.RAMP || '30s';
// A request over a second is critically bad: a run passes only while every operation's p99 stays under it.
const P99_MS = Number(__ENV.P99_MS || 1000);
const LOG_FAILURES = Number(__ENV.LOG_FAILURES || 20); // per VU: request and answer of a failed check

const adminHeaders = { 'Content-Type': 'application/json', 'X-API-Key': __ENV.ADMIN_KEY };
const publicHeaders = { 'X-API-Key': __ENV.PUBLIC_KEY };

// --- the wire's numbers (protocol/spec/enums) -------------------------------------------------

// PostingResult
const POSTED = 1, ALREADY_POSTED = 2, NOTHING_TO_POST = 3;
const RESULT_NAMES = {
  1: 'posted', 2: 'already_posted', 3: 'nothing_to_post', 4: 'insufficient_funds', 5: 'account_closed',
  6: 'precondition_failed', 7: 'idempotency_conflict', 8: 'invalid', 9: 'unavailable', 10: 'retry_transaction',
};
// MoneyType + Currency
const EUR = { money_type_id: 1, currency_id: 978 };
const USD = { money_type_id: 1, currency_id: 840 };
const CHIPS = { money_type_id: 4, currency_id: 2001 }; // TournamentChips, TournamentChip
const PLAY = { money_type_id: 2, currency_id: 2002 }; // PlayMoney, PlayMoneyChip
// UpdateBalanceReason
const R = {
  INITIAL: 1, MANUAL_EDIT: 2, LOGIC_ERROR_RESTORE: 3, WITHDRAWAL_DECLINE_BY_PRM: 8, WITHDRAWAL_CANCEL_BY_PLAYER: 9,
  BUY_IN: 12, REBUY: 13, CASHOUT: 15, WIN_LOSS: 16, TOURNAMENT_LOGIC_ERROR_RESTORE: 22, SHOWDOWN_WIN_LOSS: 24,
  SIGN_UP_BONUS: 50, VOLUNTEER_SALARY: 60, MORAL_DAMAGE_REFUND: 61, KICK_STARTER_BONUS: 67, VOLUNTEER_END_SESSION: 71,
  CASINO_BET: 74, CASINO_WIN: 75, CASINO_ROLLBACK: 77, DEPOSIT_REFUNDED_NON_VERIFIED_CARD: 81, PRESAVED_BALANCE: 83,
  WITHDRAWAL_REJECT_BY_RISK_MANAGER: 91, CASINO_WAGERING_BET: 94,
};
// ConfiscatedFrom, HangingMoney
const FROM_AVAILABLE = 1, FROM_PENDING_WITHDRAWAL = 2, FROM_WITHHELD = 3;
const HANGING_TABLE = 1, HANGING_WAITLIST_ENTRY = 2;

// --- every operation, for the per-operation thresholds ---------------------------------------

const POSTINGS = [
  '/deposit/approve', '/deposit/hold', '/deposit/release', '/deposit/refund', '/deposit/charge_back',
  '/withdrawal/request', '/withdrawal/pay', '/withdrawal/return', '/withdrawal/withhold',
  '/funds/confiscate', '/debt/write_off',
  '/poker/waitlist/reserve', '/poker/waitlist/return', '/poker/buy_in', '/poker/cash_out',
  '/poker/hand_nets/settle', '/poker/restore', '/poker/rakeback/pay',
  '/tournament/buy_in', '/tournament/cash_out', '/tournament/refund', '/tournament/prize/award', '/tournament/close',
  '/casino/bet/place', '/casino/win/pay', '/casino/roll_back', '/casino/deposit/reserve', '/casino/deposit/release',
  '/casino/bonus/activate', '/casino/bonus/win/hold', '/casino/bonus/settle',
  '/promo/credit', '/compensation/pay', '/payroll/pay', '/managed/top_up', '/managed/flush',
  '/p2p/transfer', '/balance/adjust', '/balance/open', '/currency/convert', '/entry/reverse',
];
// Reads are tagged without the path's parameters (a tag value with braces or colons breaks a threshold).
const READS = ['/health', '/players/balances', '/players/withdrawal_revision', '/entries'];

const thresholds = { checks: ['rate>0.99'], http_req_duration: [`p(99)<${P99_MS}`] };
for (const op of POSTINGS.concat(READS)) {
  thresholds[`http_req_duration{op:${op}}`] = [`p(99)<${P99_MS}`];
  thresholds[`http_reqs{op:${op}}`] = ['count>0'];
}

export const options = {
  scenarios: {
    flows: {
      executor: 'ramping-arrival-rate',
      startRate: 1,
      timeUnit: '1s',
      preAllocatedVUs: Number(__ENV.VUS || Math.max(5, RATE * 2)),
      maxVUs: Number(__ENV.MAX_VUS || Math.max(20, RATE * 10)),
      stages: [
        { duration: RAMP, target: RATE },
        { duration: DURATION, target: RATE },
        { duration: RAMP, target: 0 },
      ],
    },
  },
  thresholds,
  summaryTrendStats: ['avg', 'med', 'p(95)', 'p(99)', 'max'],
};

// --- helpers ----------------------------------------------------------------------------------

class FlowAborted extends Error {}

function uuid() {
  return 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, c => {
    const r = Math.random() * 16 | 0;
    return (c === 'x' ? r : (r & 0x3 | 0x8)).toString(16);
  });
}
const ref = () => `lt-${uuid()}`; // an ExternalRefId or IdempotencyKey, unique per call
const pick = list => list[Math.floor(Math.random() * list.length)];
const between = (lo, hi) => lo + Math.floor(Math.random() * (hi - lo + 1));
// Players from a range of a trillion ids, so two iterations never share one.
const newPlayer = () => 1000000000000 + Math.floor(Math.random() * 1000000000000);
const provider = () => between(1, 20); // PaymentProvider: each one is its own clearing account
const aggregator = () => pick(['evo', 'pragmatic', 'slotegrator']);
const campaign = () => `lt-campaign-${between(1, 8)}`;
const funds = (amount, config = EUR) => Object.assign({}, config, { amount });

let failuresLogged = 0;
function logFailure(what, body, res) {
  if (failuresLogged >= LOG_FAILURES) return;
  failuresLogged++;
  console.error(`FAILED ${what}\n  request: ${body}\n  answer: ${res.status} ${String(res.body).slice(0, 2000)}`);
}

// post(path, item, expected): the item as a batch of one; checks 207 and the receipt's result,
// returns the receipt. A failed check ends the flow (the next steps depend on this one).
function post(path, item, expected = POSTED) {
  const body = JSON.stringify([item]);
  const res = http.post(ADMIN_URL + path, body, { headers: adminHeaders, tags: { op: path, name: path } });
  let receipt = null;
  if (res.status === 207) {
    try { receipt = res.json()[0]; } catch (e) { receipt = null; }
  }
  const name = `${path} → ${RESULT_NAMES[expected]}`;
  const ok = check(res, { [name]: () => receipt !== null && receipt.result === expected }, { op: path });
  if (!ok) {
    logFailure(name, body, res);
    throw new FlowAborted(name);
  }
  return receipt;
}

function get(op, url, headers = publicHeaders) {
  const res = http.get(url, { headers, tags: { op, name: op } });
  const name = `GET ${op} → 200`;
  if (!check(res, { [name]: r => r.status === 200 }, { op })) {
    logFailure(name, url, res);
    throw new FlowAborted(name);
  }
  return res;
}
const readBalances = player => get('/players/balances', `${PUBLIC_URL}/players/${player}/balances`);
const readEntry = receipt => get('/entries', `${PUBLIC_URL}/entries/${receipt.journal_entry_id}`);
const readWithdrawalRevision = player => get('/players/withdrawal_revision', `${PUBLIC_URL}/players/${player}/withdrawal_revision`);

// Payment bodies: a deposit, withdrawal or hold, named by its transaction.
const payment = (player, amount, transaction, p) => ({ player_id: player, funds: funds(amount), provider: p, transaction_id: transaction });
const deposit = (player, amount) => post('/deposit/approve', payment(player, amount, uuid(), provider()));

const bet = (player, agg, round, tx, amount, extra = {}) =>
  post('/casino/bet/place', Object.assign({ player_id: player, aggregator_id: agg, round_id: round, aggregator_tx_id: tx, reason_id: R.CASINO_BET, stake: funds(amount) }, extra));
const win = (player, agg, round, tx, amount, extra = {}, expected = amount > 0 ? POSTED : NOTHING_TO_POST) =>
  post('/casino/win/pay', Object.assign({ player_id: player, aggregator_id: agg, round_id: round, aggregator_tx_id: tx, reason_id: R.CASINO_WIN, funds: funds(amount) }, extra), expected);

// --- flows ------------------------------------------------------------------------------------

// A deposit (sometimes with the provider's fee paid by the house), sometimes the webhook again,
// and the journal entry read back.
function depositFlow() {
  const player = newPlayer();
  const item = payment(player, between(1000, 20000), uuid(), provider());
  if (Math.random() < 0.2) item.house_absorbed_fee = funds(between(10, 200));
  const receipt = post('/deposit/approve', item);
  if (Math.random() < 0.1) post('/deposit/approve', item, ALREADY_POSTED);
  if (Math.random() < 0.3) readEntry(receipt);
  if (Math.random() < 0.3) readBalances(player);
}

// A deposit, then casino rounds: a stake and a win (a lost round's win of 0 posts nothing).
function casinoRoundsFlow() {
  const player = newPlayer();
  deposit(player, 5000);
  const agg = aggregator();
  const rounds = between(1, 5);
  for (let i = 0; i < rounds; i++) {
    const round = ref();
    bet(player, agg, round, ref(), between(100, 500));
    win(player, agg, round, ref(), Math.random() < 0.5 ? 0 : between(1, 1000));
  }
  if (Math.random() < 0.2) readBalances(player);
}

// Deposit → P2P transfer → withdrawal request → withdrawal paid (fee to the house, tax).
function withdrawalPaidFlow() {
  const alice = newPlayer(), bob = newPlayer();
  deposit(alice, 10000);
  post('/p2p/transfer', { from_player_id: alice, to_player_id: bob, funds: funds(3000), idempotency_key: ref() });
  const tx = uuid(), p = provider();
  post('/withdrawal/request', payment(alice, 4000, tx, p));
  post('/withdrawal/pay', Object.assign(payment(alice, 4000, tx, p), { fee_to_house: funds(150), tax: funds(100), tax_country: 'BR' }));
  readWithdrawalRevision(alice);
  readBalances(bob);
}

// Withdrawals that don't leave: one returned, one withheld and confiscated, one confiscated from
// pending; then a confiscation from available.
function withdrawalDeclinedFlow() {
  const player = newPlayer();
  deposit(player, 10000);
  const p = provider();
  const returned = uuid();
  post('/withdrawal/request', payment(player, 1000, returned, p));
  post('/withdrawal/return', Object.assign(payment(player, 1000, returned, p), { reason_id: R.WITHDRAWAL_CANCEL_BY_PLAYER }));
  const withheld = uuid();
  post('/withdrawal/request', payment(player, 500, withheld, p));
  post('/withdrawal/withhold', Object.assign(payment(player, 500, withheld, p),
    { reason_id: pick([R.WITHDRAWAL_DECLINE_BY_PRM, R.WITHDRAWAL_REJECT_BY_RISK_MANAGER]) }));
  const confiscation = (amount, from, extra = {}) => Object.assign({
    player_id: player, idempotency_key: ref(), funds: funds(amount), from, actor: 'loadtest', comment: 'k6 load test',
  }, extra);
  post('/funds/confiscate', confiscation(500, FROM_WITHHELD, { transaction_id: withheld }));
  post('/withdrawal/request', payment(player, 700, uuid(), p));
  post('/funds/confiscate', confiscation(700, FROM_PENDING_WITHDRAWAL));
  post('/funds/confiscate', confiscation(300, FROM_AVAILABLE));
}

// Held deposits: one released, one refunded; the released one is spent in part and charged back,
// which leaves a debt the house writes off.
function heldDepositFlow() {
  const player = newPlayer();
  const p = provider();
  const released = uuid();
  post('/deposit/hold', payment(player, 5000, released, p));
  post('/deposit/release', { player_id: player, money_config: EUR, provider: p, transaction_id: released });
  const refunded = uuid();
  post('/deposit/hold', payment(player, 2000, refunded, p));
  post('/deposit/refund', { player_id: player, money_config: EUR, provider: p, transaction_id: refunded, reason_id: R.DEPOSIT_REFUNDED_NON_VERIFIED_CARD });
  bet(player, aggregator(), ref(), ref(), 2000); // spent: the chargeback leaves 20.00 of debt
  post('/deposit/charge_back', Object.assign(payment(player, 5000, released, p), { provider_status: 'chargeback' }));
  post('/debt/write_off', { player_id: player, idempotency_key: ref(), money_config: EUR, actor: 'loadtest', comment: 'k6 load test: uncollectable' });
}

// A casino rollback of a stake and a win the player already asked to withdraw: the rest becomes
// debt, which the house writes off.
function casinoRollbackFlow() {
  const player = newPlayer();
  deposit(player, 1000);
  const agg = aggregator(), round = ref(), betTx = ref(), winTx = ref();
  bet(player, agg, round, betTx, 1000);
  win(player, agg, round, winTx, 5000);
  post('/withdrawal/request', payment(player, 4500, uuid(), provider()));
  post('/casino/roll_back', {
    player_id: player, aggregator_id: agg, round_id: round, aggregator_tx_id: ref(), reason_id: R.CASINO_ROLLBACK,
    money_config: EUR, target_tx_ids: [betTx, winTx],
  });
  post('/debt/write_off', { player_id: player, idempotency_key: ref(), money_config: EUR, actor: 'loadtest', comment: 'k6 load test: rollback debt' });
}

// The casino bonus wallet (v2), as docs/examples/story.py walks it: a reserved deposit becomes a
// bonus's principal; bets and wins owned by the bonus; a poker win held; settled, then a late
// settle; a freespin bonus cancelled and a win after the cancel; a reservation released.
function casinoBonusFlow() {
  const player = newPlayer();
  const agg = aggregator();
  const qualifying = uuid();
  post('/deposit/approve', payment(player, 10000, qualifying, provider()));
  post('/casino/deposit/reserve', { player_id: player, deposit_id: qualifying, funds: funds(10000) });
  const fixed = ref();
  post('/casino/bonus/activate', { player_id: player, bonus_id: fixed, deposit_id: qualifying, money_config: EUR, cashout_cap: funds(50000) });
  deposit(player, 2000); // real money next to the bonus: the held poker win comes from it
  const round = ref();
  bet(player, agg, round, ref(), 3000, { bonus_id: fixed });
  win(player, agg, round, ref(), 8000, { bonus_id: fixed });
  post('/casino/bonus/win/hold', { player_id: player, idempotency_key: ref(), reason_id: R.WIN_LOSS, bonus_id: fixed, funds: funds(1000) });
  const settle = (bonus, settlement, balance, completed) => post('/casino/bonus/settle', {
    player_id: player, bonus_id: bonus, campaign_id: campaign(), settlement_id: settlement, bonus_balance: funds(balance), completed,
  });
  settle(fixed, fixed, 4000, true);
  settle(fixed, ref(), 2000, true); // a late settle, within what is left of the allowance
  const freespin = ref();
  post('/casino/bonus/activate', { player_id: player, bonus_id: freespin, money_config: EUR });
  const round2 = ref();
  win(player, agg, round2, ref(), 1500, { bonus_id: freespin });
  settle(freespin, freespin, 0, false);
  win(player, agg, round2, ref(), 700, { bonus_id: freespin }); // after the cancel
  const notGranted = uuid();
  post('/deposit/approve', payment(player, 2000, notGranted, provider()));
  post('/casino/deposit/reserve', { player_id: player, deposit_id: notGranted, funds: funds(2000) });
  post('/casino/deposit/release', { player_id: player, money_config: EUR, deposit_id: notGranted });
  if (Math.random() < 0.3) readBalances(player);
}

// A cash table: a waitlist entry returned, a buy-in, a seat from the waitlist, two hands (the
// second empties one player, who leaves), rakeback to available and to the table, a promo to the
// table, a rebuy, a partial and a full cash out; then crash restores of a table and a waitlist entry.
function pokerCashFlow() {
  const p1 = newPlayer(), p2 = newPlayer();
  deposit(p1, 10000);
  deposit(p2, 10000);
  const table = ref();
  const firstEntry = ref();
  post('/poker/waitlist/reserve', { player_id: p1, idempotency_key: ref(), waitlist_entry_id: firstEntry, funds: funds(2000) });
  post('/poker/waitlist/return', { player_id: p1, idempotency_key: ref(), money_config: EUR, waitlist_entry_id: firstEntry });
  post('/poker/buy_in', { player_id: p1, idempotency_key: ref(), reason_id: R.BUY_IN, table_id: table, funds: funds(3000) });
  const seat = ref();
  post('/poker/waitlist/reserve', { player_id: p2, idempotency_key: ref(), waitlist_entry_id: seat, funds: funds(2500) });
  post('/poker/buy_in', { player_id: p2, idempotency_key: ref(), reason_id: R.BUY_IN, table_id: table, funds: funds(2000), waitlist_entry_id: seat });
  const hand = (id, players, reason) => post('/poker/hand_nets/settle',
    { idempotency_key: `hand:${table}:${id}`, table_id: table, hand_id: `${table}:${id}`, rake: funds(50), reason_id: reason, players });
  hand('1', [
    { player_id: p1, net: funds(-500), participation: 300000, left_table: false },
    { player_id: p2, net: funds(450), participation: 200000, left_table: false },
  ], R.WIN_LOSS);
  post('/poker/rakeback/pay', { player_id: p1, idempotency_key: ref(), funds: funds(30) });
  post('/poker/cash_out', { player_id: p2, idempotency_key: ref(), reason_id: R.CASHOUT, table_id: table, money_config: EUR, funds: funds(1000) });
  post('/poker/buy_in', { player_id: p2, idempotency_key: ref(), reason_id: R.REBUY, table_id: table, funds: funds(500) });
  hand('2', [
    { player_id: p1, net: funds(-2500), participation: 1, left_table: true },
    { player_id: p2, net: funds(2450), participation: 1, left_table: false },
  ], R.SHOWDOWN_WIN_LOSS);
  post('/poker/rakeback/pay', { player_id: p2, idempotency_key: ref(), funds: funds(30), table_id: table });
  post('/promo/credit', { player_id: p2, idempotency_key: ref(), reason_id: R.KICK_STARTER_BONUS, campaign_id: campaign(), funds: funds(100), table_id: table });
  post('/poker/cash_out', { player_id: p2, idempotency_key: ref(), reason_id: R.CASHOUT, table_id: table, money_config: EUR });
  // A game server crashed: what it left on a table and in a waitlist entry goes back.
  const crashed = ref();
  post('/poker/buy_in', { player_id: p1, idempotency_key: ref(), reason_id: R.BUY_IN, table_id: crashed, funds: funds(1500) });
  const run = ref();
  post('/poker/restore', { player_id: p1, money_config: EUR, kind: HANGING_TABLE, ref: crashed, restore_run_id: run });
  const hanging = ref();
  post('/poker/waitlist/reserve', { player_id: p1, idempotency_key: ref(), waitlist_entry_id: hanging, funds: funds(800) });
  post('/poker/restore', { player_id: p1, money_config: EUR, kind: HANGING_WAITLIST_ENTRY, ref: hanging, restore_run_id: run });
  if (Math.random() < 0.3) readBalances(p2);
}

// A tournament: registrations (one from a waitlist entry), a refund, a rebuy, a hand in chips that
// knocks one player out, the winner's chips burned, two prizes, the close (the pool's rest to the
// house); then a freeroll whose prize needs an overlay, closed with nothing left.
function tournamentFlow() {
  const a = newPlayer(), b = newPlayer(), c = newPlayer();
  for (const p of [a, b, c]) deposit(p, 5000);
  const t = ref(), session = `${t}-t1`;
  const seat = (player, extra) => Object.assign({ player_id: player, idempotency_key: ref(), tournament_id: t, session_id: session }, extra);
  post('/tournament/buy_in', seat(a, { buy_in: funds(1000), fee: funds(100), chips: funds(10000, CHIPS), reason_id: R.BUY_IN }));
  const entry = ref();
  post('/poker/waitlist/reserve', { player_id: b, idempotency_key: ref(), waitlist_entry_id: entry, funds: funds(1200) });
  post('/tournament/buy_in', seat(b, { waitlist_entry_id: entry, buy_in: funds(1000), fee: funds(100), chips: funds(10000, CHIPS), reason_id: R.BUY_IN }));
  post('/tournament/buy_in', seat(c, { buy_in: funds(1000), fee: funds(100), chips: funds(10000, CHIPS), reason_id: R.BUY_IN }));
  post('/tournament/refund', seat(c, { buy_in: funds(1000), fee: funds(100), reason_id: R.TOURNAMENT_LOGIC_ERROR_RESTORE, chip_config: CHIPS }));
  post('/tournament/buy_in', seat(a, { buy_in: funds(1000), fee: funds(100), chips: funds(5000, CHIPS), reason_id: R.REBUY }));
  post('/poker/hand_nets/settle', {
    idempotency_key: `hand:${session}:1`, table_id: session, hand_id: `${session}:1`, rake: funds(0, CHIPS), reason_id: R.WIN_LOSS,
    players: [
      { player_id: a, net: funds(10000, CHIPS), participation: 0, left_table: false },
      { player_id: b, net: funds(-10000, CHIPS), participation: 0, left_table: true },
    ],
  });
  post('/tournament/cash_out', seat(a, { money_config: CHIPS }));
  post('/tournament/prize/award', { player_id: a, tournament_id: t, prize_id: 'place-1', funds: funds(2000) });
  post('/tournament/prize/award', { player_id: b, tournament_id: t, prize_id: 'place-2', funds: funds(500) });
  post('/tournament/close', { tournament_id: t, money_config: EUR, chip_config: CHIPS }); // 5.00 left → house
  const freeroll = ref();
  post('/tournament/buy_in', { player_id: c, idempotency_key: ref(), tournament_id: freeroll, session_id: `${freeroll}-t1`,
    buy_in: funds(500), fee: funds(0), chips: funds(0, CHIPS), reason_id: R.BUY_IN });
  post('/tournament/prize/award', { player_id: c, tournament_id: freeroll, prize_id: 'place-1', funds: funds(800) });
  post('/tournament/close', { tournament_id: freeroll, money_config: EUR, chip_config: CHIPS }, NOTHING_TO_POST);
}

// House money to a player: a sign-up promo spent by a partial wagering bet, a compensation that
// is reversed (twice: the second is the first reversal), payroll paid and partly taken back.
function promoAndPayrollFlow() {
  const player = newPlayer();
  post('/promo/credit', { player_id: player, idempotency_key: ref(), reason_id: R.SIGN_UP_BONUS, campaign_id: campaign(), funds: funds(300) });
  bet(player, aggregator(), ref(), ref(), 500, { reason_id: R.CASINO_WAGERING_BET, partial: true }); // takes the 3.00 there is
  const compensation = post('/compensation/pay', { player_id: player, idempotency_key: ref(), reason_id: R.MORAL_DAMAGE_REFUND, funds: funds(300) });
  const reversal = { journal_entry_id: compensation.journal_entry_id, actor: 'loadtest', comment: 'k6 load test: paid to the wrong player', reason_id: R.LOGIC_ERROR_RESTORE };
  post('/entry/reverse', reversal);
  post('/entry/reverse', reversal, ALREADY_POSTED);
  post('/payroll/pay', { player_id: player, idempotency_key: ref(), reason_id: R.VOLUNTEER_SALARY, funds: funds(1000) });
  post('/payroll/pay', { player_id: player, idempotency_key: ref(), reason_id: R.VOLUNTEER_END_SESSION, funds: funds(-200) });
}

// A house-managed player: topped up, plays a round, flushed back to the house.
function managedFlow() {
  const player = newPlayer();
  post('/managed/top_up', { player_id: player, idempotency_key: ref(), funds: funds(5000) });
  const agg = aggregator(), round = ref();
  bet(player, agg, round, ref(), 1000);
  win(player, agg, round, ref(), between(0, 2000));
  post('/managed/flush', { player_id: player, idempotency_key: ref(), money_config: EUR });
}

// Staff and account operations: opening balances (a play-money grant, a presaved balance), manual
// adjustments both ways, a currency conversion.
function adminBalanceFlow() {
  const player = newPlayer();
  post('/balance/open', { player_id: player, idempotency_key: ref(), reason_id: R.INITIAL, funds: funds(1000000, PLAY) });
  post('/balance/open', { player_id: player, idempotency_key: ref(), reason_id: R.PRESAVED_BALANCE, funds: funds(2500) });
  const adjust = amount => post('/balance/adjust', {
    player_id: player, idempotency_key: ref(), reason_id: R.MANUAL_EDIT, funds: funds(amount), actor: 'loadtest', comment: 'k6 load test: correction',
  });
  adjust(700);
  adjust(-200);
  post('/currency/convert', { player_id: player, idempotency_key: ref(), from: funds(1000), to: funds(1080, USD), rate: '1.08' });
  readBalances(player);
}

// The mix: casino rounds and deposits most, staff-only operations rarely.
const FLOWS = [
  { name: 'casino_rounds', weight: 30, run: casinoRoundsFlow },
  { name: 'deposit', weight: 20, run: depositFlow },
  { name: 'withdrawal_paid', weight: 10, run: withdrawalPaidFlow },
  { name: 'poker_cash', weight: 8, run: pokerCashFlow },
  { name: 'casino_bonus', weight: 5, run: casinoBonusFlow },
  { name: 'held_deposit', weight: 4, run: heldDepositFlow },
  { name: 'promo_payroll', weight: 4, run: promoAndPayrollFlow },
  { name: 'tournament', weight: 3, run: tournamentFlow },
  { name: 'withdrawal_declined', weight: 3, run: withdrawalDeclinedFlow },
  { name: 'casino_rollback', weight: 2, run: casinoRollbackFlow },
  { name: 'managed', weight: 2, run: managedFlow },
  { name: 'admin_balance', weight: 2, run: adminBalanceFlow },
];
const TOTAL_WEIGHT = FLOWS.reduce((sum, f) => sum + f.weight, 0);

function chooseFlow() {
  // The first iterations run every flow once, so even a short run covers every operation.
  const n = exec.scenario.iterationInTest;
  if (n < FLOWS.length) return FLOWS[n];
  let x = Math.random() * TOTAL_WEIGHT;
  for (const f of FLOWS) {
    x -= f.weight;
    if (x < 0) return f;
  }
  return FLOWS[0];
}

export function setup() {
  get('/health', `${PUBLIC_URL}/health`, {});
}

export default function () {
  const flow = chooseFlow();
  try {
    flow.run();
  } catch (e) {
    if (!(e instanceof FlowAborted)) throw e;
  }
}
