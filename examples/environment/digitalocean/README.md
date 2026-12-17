# The example services' environment on DigitalOcean

What every example service on DigitalOcean shares: one DOKS cluster (in the region's default VPC), the account's container
registry and metrics-server. A service brings only what is its own (its databases, its namespace, its
RabbitMQ) in its own two stacks, `examples/<service>/infra/digitalocean/{cloud,k8s}`. No service
creates, names or reads another service's infrastructure; a service that calls another reads only that
service's outputs (billing reads the ledger's endpoints and API keys).

## Names

One rule, so a name says whose a thing is and where it runs:

| What | Name | Staging |
| --- | --- | --- |
| The environment | `boxpp-<stage>` (`var.environment`) | `boxpp-staging` |
| Its DOKS cluster (in the region's default VPC) | the environment's name | `boxpp-staging` |
| The cluster's node pool | `<environment>-pool` | `boxpp-staging-pool` |
| The container registry (one per account) | `boxpp` | `registry.digitalocean.com/boxpp` |
| A service's image | `<service>-service:<git sha>` (a test tool: its own name) | `ledger-service`, `billing-service`, `psp-emulator` |
| A service's managed database | `<environment>-<resource>`, the resource as its spec names it (`postgres: [ledger]`) | `boxpp-staging-ledger`, `boxpp-staging-billing` |
| Its read replica | `<database>-replica` | `boxpp-staging-ledger-replica` |
| A service's namespace | the service's name | `ledger`, `billing` |
| A stack's state | `<environment>/<owner>/<stack>.tfstate` in the bucket `boxpp-terraform` | `boxpp-staging/ledger/k8s.tfstate` |

A database resource's name is unique in the environment: a database belongs to one service (boxpp's
rule), and services name theirs after themselves.

## Terraform state

Every stack keeps its state in the Spaces bucket `boxpp-terraform` (fra1, private, versioned: every
earlier state can be restored), never in git and never only on a laptop: it holds the database
passwords, the API keys and the cluster's credentials. A run locks its stack with a lock file beside the
state (`use_lockfile`, Terraform 1.10 or later; Spaces refuses a second conditional write), so two
applies of one stack can't overlap. Stacks read each other's outputs from the bucket
(`service/infra/modules/digitalocean/stack-state`).

The bucket's key is a Spaces access key limited to that bucket (read and write). `tools/boxpp-terraform`
passes `AWS_ACCESS_KEY_ID` and `AWS_SECRET_ACCESS_KEY` to Terraform, and when they aren't set reads them
from `~/.config/boxpp/spaces.env` (or `$BOXPP_SPACES_ENV`): two lines, `AWS_ACCESS_KEY_ID=…` and
`AWS_SECRET_ACCESS_KEY=…`, readable only by you. Ask the account's owner for a key (`doctl spaces keys
create <name> --grants 'bucket=boxpp-terraform;permission=readwrite'`).

Another environment (production): every stack's `init -backend-config="key=boxpp-production/<owner>/<stack>.tfstate"`
and `-var environment=boxpp-production`.

## Order

From the repository root, with `DIGITALOCEAN_TOKEN` set (a DigitalOcean API token, read and write):

```sh
tools/boxpp-terraform -chdir=examples/environment/digitalocean/cloud init
tools/boxpp-terraform -chdir=examples/environment/digitalocean/cloud apply   # ~8 min: the cluster
tools/boxpp-terraform -chdir=examples/environment/digitalocean/k8s init
tools/boxpp-terraform -chdir=examples/environment/digitalocean/k8s apply
doctl kubernetes cluster kubeconfig save boxpp-staging
```

Then each service's two stacks (`examples/ledger_service/infra/digitalocean/README.md`, then
`examples/billing_service/infra/digitalocean/README.md`: billing calls the ledger). The images come from
the services' GitHub workflows, which push to the registry named by the repository variable
`DIGITALOCEAN_REGISTRY` (`boxpp`).

All of it at once, the ledger and billing included, with the images built from a branch or tag:

```sh
DIGITALOCEAN_TOKEN=… examples/environment/digitalocean/recreate.sh develop
```

`recreate.sh` applies every stack in the order above and dispatches the image workflows as soon as the
registry exists, so the images build while the cluster is made; it prints each step's time. From
nothing it took 26 min 37 s on 2026-12-17 with the images after the cluster: the images (12 min) were the
longest step, which this order takes off the critical path.

Nodes count against the account's Droplet limit (`doctl account get`: 3 here), so `max_nodes` is 3.

To remove everything: each service's k8s stack, then its cloud stack, then this folder's k8s and cloud
stacks (7 min). Destroy the k8s stacks while the cluster has nodes: with none, a namespace can't finish
deleting (Kubernetes waits for every API, metrics-server's included) and the destroy times out.
Destroying the registry deletes its images.

**No VPC of its own.** The cluster runs in the region's default VPC, and each service's database joins it,
behind a firewall that admits only the cluster. DigitalOcean keeps a region's default VPC and refuses to
delete it, so an environment that owned one couldn't be destroyed cleanly: staging's first VPC (made as
`ledger-staging`) had become fra1's default that way. That VPC, renamed `boxpp-staging`, is fra1's default
now; Terraform no longer manages it (2026-12-16). Every environment in a region shares its default VPC; an
environment that must be isolated at the network level (production) goes to another region or gets a VPC
of its own.
