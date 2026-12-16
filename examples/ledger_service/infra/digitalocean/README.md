# ledger_service on DigitalOcean Kubernetes

The ledger in a DigitalOcean Kubernetes (DOKS) cluster that adds pods as load rises and nodes as
the pods need them, on a managed PostgreSQL. This page is the design, with the reasons, and the
steps to bring it up for the first time. The cluster, its VPC, the registry and metrics-server are
the environment's, shared with the other services (`examples/environment/digitalocean`: the names,
where the state is, the order).

## What runs where

```
                 DigitalOcean VPC (private network)
 ┌────────────────────────────────────────────────────────────────────┐
 │  DOKS cluster: node pool s-2vcpu-4gb, autoscaled 2..4 nodes        │
 │  ┌─────────────────────────────────────────────────────────────┐   │
 │  │ namespace ledger                                            │   │
 │  │  Deployment ledger-service        HPA: 2..6 pods on CPU ────┼─┐ │
 │  │  Deployment ledger-service-chron  1 pod: chron/reconcile ───┼─┤ │
 │  │  Job ledger-service-migrate-…     once per migration change ┼─┤ │
 │  │  Service ledger-service           ClusterIP 9180/9181       │ │ │
 │  │  StatefulSet …-rabbitmq-payments  1 node, 10 GiB volume     │ │ │
 │  └─────────────────────────────────────────────────────────────┘ │ │
 │  metrics-server (the HPA reads pod CPU from it)                  │ │
 └──────────────────────────────────────────────────────────────────┼─┘
                                                                    ▼
        managed PostgreSQL 18 ── PgBouncer pool `ledger` (transaction mode)
        firewall: the cluster only
 container registry: registry.digitalocean.com/<registry>/ledger-service:<git sha>
```

Two Terraform stacks, because Terraform's Kubernetes provider needs a cluster that already exists:

| Stack | Creates | boxpp modules |
| --- | --- | --- |
| `cloud/` | a managed PostgreSQL per spec `postgres:` resource (`boxpp-staging-ledger`, its replica `boxpp-staging-ledger-replica`) | `digitalocean/postgres` |
| `k8s/` | namespace, pull secret, RabbitMQ, migrations Job, the two Deployments, Service, HPA, PodDisruptionBudget | `kubernetes/service-environment` (+ `rabbitmq`, `migrations`) |

Both read the spec's `resources:` (`service/infra/modules/spec`), as `infra/local` does: the spec
stays the only list of what the service needs.

## How it scales

Two autoscalers work together:

1. **The HorizontalPodAutoscaler** watches the ledger pods' CPU. Each pod requests 500m (half a
   CPU); above 70% of that on average it adds pods (up to doubling a minute), and it removes one a
   minute after 5 quiet minutes. Between 2 and 6 pods.
2. **The cluster autoscaler** (built into DOKS) adds a node when a pod doesn't fit anywhere, and
   removes one that has stayed underused. Between 2 and 4 nodes, the cost ceiling. A new node takes
   a few minutes; that's why the HPA starts at 70%, not 100%.

**The database does not scale on demand**, and it is the ceiling. PostgreSQL has one writer;
DigitalOcean resizes it by hand (minutes, online) and grows only its disk by itself. More pods past
the database's limit only add connections, so:

- **A resize up is one-way for the disk.** Moving to a larger plan grows the primary's and the
  replica's disks to that plan's size, and DigitalOcean never shrinks a disk: back on the smaller
  plan the primary keeps the larger disk, and a replica can't return to a plan whose disk limit is
  below it. Staging's 4-vCPU test (2026-12-15) left both at 140 GiB, so the database was recreated
  afterwards (`terraform apply -replace='module.postgres["ledger"].digitalocean_database_cluster.this'`,
  which replaces the replica too). Measured there: ~640 req/s under 1 s on 2 vCPU, ~945–1,000 on 4
  (HANDOVER).
- **A recreated database isn't migrated by itself**: the migration Job's name hashes only the
  migration files, so it doesn't run again. Apply `-target=module.ledger.module.migrations` (the new
  URLs), rerun the Job, then apply the rest.

- `max_replicas` is set from the database, not from the nodes. Measured locally (Postgres on 8
  CPUs): ~6k sharded casino bets/s at the limit, ~900/s for one unsharded clearing account. A
  2 vCPU managed database should take roughly a quarter of that; measure it (below) and raise
  `max_replicas` together with `database_size`.
- PgBouncer sits in front: each pod keeps 24 connections to it (and has 24 HTTP threads per
  server), and it keeps 75 to PostgreSQL. In the cloud a posting is a dozen round trips over the
  network, so the postings in flight, not the database's CPU, set the throughput: the first
  staging run, with 8 and 4 threads, posted 162 deposits/s at 10% database CPU and never woke the
  autoscaler (pods waiting use no CPU). Locally, with no network, more than ~32 connections on 8
  CPUs lowered throughput, so measure before raising further. Six pods add connections to
  PgBouncer, not to PostgreSQL. Transaction mode is safe here: the service uses no
  prepared statements, `SET` or advisory locks (sqlpp11 runs plain statements).
- RabbitMQ absorbs bursts of payment events: a queue that grows is work waiting at the speed the
  database allows, not lost work. The HTTP side answers 503 "database busy".

### Sizing, from measurements

On the local Docker stack (`ledger-service-service`, 2026-12-14), 32 clients posting deposits:

| | Measured |
| --- | --- |
| Ledger process memory | 6–10 MiB |
| Ledger CPU | ~0.45 CPU at ~700 postings/s, every request logged |
| Postgres CPU | 100% of one core (one PSP clearing row: the single-row limit) |

So a pod requests `500m` CPU and `64Mi` memory (limit `256Mi`); it has no CPU limit, because a
CPU limit throttles a pod even when the node is idle. At the 70% target a pod handles roughly
500 postings/s. Logging every request and 2xx answer costs CPU at that rate: the cloud settings
log only errors (`log_successful_requests`).

Two of these pods fit a 2 vCPU node beside the system pods. Smaller nodes would waste a larger share
on the system pods; larger ones would make each scale step coarser and dearer. Staging, at rest,
is about 2 nodes (~$24 each), the database (~$61), the registry ($5) and a 10 GiB volume ($1):
roughly $115 a month, ~$165 at 4 nodes (list prices as of writing: check DigitalOcean's pricing
pages). No load balancer: the ledger is reachable only inside the cluster.

## Rolling updates and migrations

A new image tag is a rolling update: Kubernetes starts one new pod, waits until `/health` answers
(readiness), then stops one old pod, and repeats (`max_surge 1`, `max_unavailable 0`). A stopping pod
gets 5 seconds out of the Service before SIGTERM, which boxpp handles by draining its resources.
`kubectl -n ledger rollout undo deployment/ledger-service` goes back the same way.

The migrations Job runs first, and **old pods then run on the new schema** for a minute or two.
So every migration must work with the release before it: **expand, then contract**. Add a column
or table now; stop using the old one in this release; drop it in a later one. Never rename or drop
what the running release still reads.

The Job uses two database users: `ledger_owner` runs dbmate and owns the tables; `ledger`, the
service's user, gets `SELECT, INSERT, UPDATE, DELETE` on the rows and nothing on the schema. The
journal's append-only triggers stay the guard against UPDATE and DELETE on the journal tables.

## One reconciler

`chron/reconcile` runs every minute and keeps its checkpoints in the database. Run by every pod, it
would repeat the same work and race on the checkpoints. The `ledger-service` pods run with
`base.chron_enabled: false` (a boxpp setting, default true); one more pod, `ledger-service-chron`,
runs the jobs. Its strategy is `Recreate`, so an old and a new one never overlap. It consumes
RabbitMQ like the others, but isn't behind the Service.

## First time, step by step

You need: Docker (`tools/boxpp-terraform` runs Terraform from its image), `kubectl`, `doctl`
(`brew install kubectl doctl`), and a DigitalOcean API token with read and write scope.

1. **Token and state.** `export DIGITALOCEAN_TOKEN=<token>` and `doctl auth init` (it asks for the
   same token); the Spaces key of the state bucket in `~/.config/boxpp/spaces.env`
   (`examples/environment/digitalocean/README.md`, "Terraform state").
2. **The environment**, once for every service: `examples/environment/digitalocean/README.md`
   ("Order"). `kubectl get nodes` then lists the nodes.
3. **Cloud stack**, the ledger's database:

   ```sh
   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/cloud init
   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/cloud apply
   ```

   About 10 minutes, mostly the database and its replica.
4. **The image.** DigitalOcean's nodes are x86 (amd64); a Mac with Apple silicon builds arm64, and
   building amd64 there under emulation takes hours. The GitHub workflow `ledger image`
   (`.github/workflows/ledger-image.yml`) builds it on an amd64 runner, runs every test (the
   Dockerfile's tester stage) and pushes `ledger-service:<commit sha>`. Once: add the repository
   secret `DIGITALOCEAN_ACCESS_TOKEN` and the variable `DIGITALOCEAN_REGISTRY` (`boxpp`). It runs by itself
   on a pull request and a push to `develop` that change the service, and by hand (Actions →
   ledger image → Run workflow) once it is on `develop`: GitHub offers the button only for a
   workflow on the default branch. A pull request's image is tagged with its head commit.
5. **Kubernetes stack**, with the commit the workflow built:

   ```sh
   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/k8s init
   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/k8s apply -var image_tag=<sha>
   ```

6. **Look around.**

   ```sh
   kubectl -n ledger get pods                 # 2 ledger-service, 1 -chron, 1 rabbitmq, the finished migrate Job
   kubectl -n ledger get hpa                  # current CPU against the 70% target
   kubectl -n ledger logs deploy/ledger-service-chron    # reconcile runs here every minute
   kubectl top pods -n ledger                 # metrics-server's numbers
   kubectl -n ledger port-forward svc/ledger-service 9180 9181
   ```

   With the port-forward open, `scripts/story.sh` works against the cluster with
   `KUBE_NAMESPACE=ledger SERVICE=deploy/ledger-service-chron RABBITMQ=ledger-service-rabbitmq-payments-0`
   and the two keys as `PUBLIC_KEY` / `ADMIN_KEY`. The API keys:
   `tools/boxpp-terraform -chdir=…/k8s output -json api_keys`.
7. **Watch it scale.** Run load through the port-forward (or from a pod in the cluster) and watch
   `kubectl -n ledger get hpa,pods -w` in a second terminal: pods appear as CPU passes 70%; when
   they no longer fit, `kubectl get nodes -w` shows a third node a few minutes later. Note the
   postings/s where the database's CPU (the control panel's Insights) reaches ~80%: that sets
   `max_replicas`.

To remove the ledger: `destroy` the k8s stack, then the cloud stack. The database's data goes with
it. The cluster stays (it is the environment's).

## First apply (staging, 2026-12-14)

Both stacks applied cleanly: the cloud stack in about 8 minutes (the cluster 7½, the database
less), the Kubernetes stack in about a minute. What it settled:

- the migrations Job's `access` step works: `doadmin` may grant `CREATE` on `public` to
  `ledger_owner`, and the service's user reads and writes rows only;
- metrics-server needs no extra flag on DOKS (`kubectl top pods` and the HPA read CPU at once);
- the GitHub build (C++ dependencies from source, every test) takes about 23 minutes on a cold
  cache, within the runner's disk;
- the node pool starts with 3 nodes whatever `min_nodes` says; the autoscaler takes the idle one
  away within about 20 minutes;
- `scripts/story.sh` passes end to end through the port-forward, RabbitMQ and reconcile included.

Still open: the database's throughput on DigitalOcean (step 6).

## Before production

- `ha_control_plane = true`, `min_nodes = 3`, and perhaps CPU-optimized nodes.
- The database on **Advanced Edition** with a standby node: since 30 Nov 2026 new Standard Edition
  clusters are capped at 4 GiB and can't add standby (failover) nodes. How Terraform creates an
  Advanced Edition cluster is not settled here yet.
- RabbitMQ on three nodes with quorum queues, if a node failure's delay matters.
- The HPA on a better signal than CPU: the `payment_events` queue's depth (KEDA) and request
  latency; a ledger pod mostly waits on the database, so its CPU understates the load.
- Readiness that checks the database pool (today `/health` always answers ok).
- Keep-alive on reads: the `public` server answers a GET with `Connection: Close` (seen locally), so
  every read opens a new TCP connection; under 32 parallel readers most connections failed.
- `sslmode=verify-full` for the database (boxpp connects with libpq's default, `prefer`: encrypted,
  certificate unchecked).
