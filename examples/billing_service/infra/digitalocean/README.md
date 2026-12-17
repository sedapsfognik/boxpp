# billing_service on DigitalOcean

Billing runs in the shared environment (`examples/environment/digitalocean`: the VPC, the DOKS cluster
`boxpp-staging`, the registry `boxpp`, metrics-server) next to the ledger, as a second service deployed on
its own and connected to the ledger by the ledger's outputs:

```
namespace ledger                          namespace billing
  ledger-service (HPA) ◀──── postings ──── billing-service (HPA) ◀── webhooks ── psp-emulator
  ledger-service-chron       balances      billing-service-chron ─── calls ────▶   (the PSPs, account_service,
  rabbitmq payments                         rabbitmq events ────── events ─────▶    the exchange-rate API)
managed PostgreSQL boxpp-staging-ledger    managed PostgreSQL boxpp-staging-billing
```

| Stack | Makes |
| --- | --- |
| `cloud/` | billing's managed PostgreSQL (`postgres: [billing]` in its spec), in the cluster's VPC, firewalled to it |
| `k8s/` | namespace `billing`: billing from its spec (boxpp's `service-environment` module, as the ledger), its RabbitMQ, the migrations Job; the PSP emulator; the load test's seed rows and its keys' secret |

The ledger's endpoints and API keys come from the ledger's k8s state in the bucket
(`boxpp-staging/ledger/k8s.tfstate`); the PSPs'
settings are rendered once from `tests/load/psps.json.tftpl` for billing and the PSP emulator, with secrets
and P2Pay's key pair made by Terraform. The PSP emulator fakes account_service too: there is no
account_service in this environment (its endpoints don't exist yet, `docs/HANDOVER.md` D6).

## Deploy

The environment and the ledger's stacks first (`examples/environment/digitalocean/README.md`,
`examples/ledger_service/infra/digitalocean/README.md`). Then, from the repository root, with the
DigitalOcean token in `DIGITALOCEAN_TOKEN` and the state bucket's key in `~/.config/boxpp/spaces.env`:

```sh
tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/cloud init
tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/cloud apply
tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/k8s init
tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/k8s apply -var image_tag=<git sha>
```

The images (`billing-service:<sha>`, `psp-emulator:<sha>`, amd64) come from `.github/workflows/billing-image.yml`.
Billing's ledger client is generated from the ledger's spec at the same commit: deploy a ledger image whose
spec matches.

## Load test

`examples/billing_service/tests/load/README.md`. In short:

```sh
RATE=20 DURATION=3m examples/billing_service/tests/load/run.sh
```

## Tear down

`destroy` k8s, then cloud. The cloud stack's database is billed while it exists (db-s-2vcpu-4gb, about
$60 a month): destroy it after a load test unless it is wanted.
