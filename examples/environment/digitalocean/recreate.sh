#!/usr/bin/env bash
# Creates all of staging from nothing, timed: this folder's environment, then the ledger and billing.
#
#   examples/environment/digitalocean/recreate.sh <ref>
#
# <ref> is a branch or tag on GitHub. The services' image workflows (ledger-image.yml, billing-image.yml)
# are dispatched on it and build its head commit, and both services are deployed with that commit as
# their image tag. The order, from what each step needs:
#
#   1. the environment's cloud stack (~8 min, the cluster). The registry exists ~20 s in, and the image
#      builds (~12 min) start then: they need only the registry, so they build while the cluster is made
#   2. once the cluster is up, in parallel: the environment's k8s stack, the ledger's and billing's
#      cloud stacks (their databases admit only the cluster, so they need its id)
#   3. once the images are built too: the ledger's k8s stack, then billing's (billing reads the ledger's)
#
# Needs DIGITALOCEAN_TOKEN (a DigitalOcean API token, read and write), the state bucket's Spaces key
# (tools/boxpp-terraform), doctl, and gh signed in to the repository. Each step's output goes to
# $LOG_DIR (default: a new temporary folder); this script prints the timeline. A failed step stops it;
# running it again applies what is missing. Don't push to <ref> while it runs: a push cancels the image
# builds it dispatched (the workflows build one commit per branch at a time).
set -uo pipefail

REF=${1:?usage: $0 <ref: a branch or tag on GitHub>}
: "${DIGITALOCEAN_TOKEN:?set DIGITALOCEAN_TOKEN}"
export DIGITALOCEAN_TOKEN
REGISTRY=${REGISTRY:-boxpp}
LOG_DIR=${LOG_DIR:-$(mktemp -d)}
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$ROOT" || exit 1

start=$(date +%s)
stamp() { printf '%s  +%4ds  %s\n' "$(date +%H:%M:%S)" $(($(date +%s) - start)) "$*"; }
trap 'kill $(jobs -p) 2> /dev/null' EXIT

apply() { # <stack under examples/> [image tag]
  local stack=$1 log="$LOG_DIR/${1//\//-}.log" t
  t=$(date +%s)
  local extra=()
  [ $# -gt 1 ] && extra=(-var "image_tag=$2")
  stamp "start  $stack"
  if tools/boxpp-terraform -chdir="examples/$stack" init -input=false -no-color > "$log" 2>&1 &&
    tools/boxpp-terraform -chdir="examples/$stack" apply -auto-approve -input=false -no-color ${extra[@]+"${extra[@]}"} >> "$log" 2>&1; then
    stamp "done   $stack in $(($(date +%s) - t)) s"
  else
    stamp "FAILED $stack after $(($(date +%s) - t)) s ($log):"
    tail -20 "$log"
    return 1
  fi
}

registry_ready() {
  local t
  t=$(date +%s)
  until doctl registry get "$REGISTRY" --access-token "$DIGITALOCEAN_TOKEN" > /dev/null 2>&1; do
    if [ $(($(date +%s) - t)) -gt 600 ]; then
      stamp "FAILED: no registry $REGISTRY after 600 s"
      return 1
    fi
    sleep 5
  done
  stamp "registry $REGISTRY exists"
}

dispatch() { # <workflow file>: runs it on $REF, prints the new run's id
  local before id
  before=$(gh run list --workflow "$1" --event workflow_dispatch --branch "$REF" -L 1 --json databaseId --jq '.[0].databaseId // 0')
  gh workflow run "$1" --ref "$REF" > /dev/null || return 1
  for _ in $(seq 1 60); do
    id=$(gh run list --workflow "$1" --event workflow_dispatch --branch "$REF" -L 1 --json databaseId --jq '.[0].databaseId // 0')
    [ "$id" != "$before" ] && { echo "$id"; return 0; }
    sleep 3
  done
  return 1
}

images() { # builds both images; writes the commit they were built from to $LOG_DIR/image-tag
  local t ledger billing ledger_sha billing_sha
  t=$(date +%s)
  if ! ledger=$(dispatch ledger-image.yml) || ! billing=$(dispatch billing-image.yml); then
    stamp "FAILED to start the image workflows on $REF"
    return 1
  fi
  ledger_sha=$(gh run view "$ledger" --json headSha --jq .headSha)
  billing_sha=$(gh run view "$billing" --json headSha --jq .headSha)
  stamp "start  images of $ledger_sha (runs $ledger, $billing)"
  if [ "$ledger_sha" != "$billing_sha" ]; then
    stamp "FAILED: $REF moved between the two dispatches ($ledger_sha, $billing_sha)"
    return 1
  fi
  gh run watch "$ledger" --exit-status --interval 30 > "$LOG_DIR/images-ledger.log" 2>&1 ||
    { stamp "FAILED ledger image (gh run view $ledger --log-failed)"; return 1; }
  stamp "done   ledger image in $(($(date +%s) - t)) s"
  gh run watch "$billing" --exit-status --interval 30 > "$LOG_DIR/images-billing.log" 2>&1 ||
    { stamp "FAILED billing images (gh run view $billing --log-failed)"; return 1; }
  stamp "done   billing and psp-emulator images in $(($(date +%s) - t)) s"
  echo "$ledger_sha" > "$LOG_DIR/image-tag"
}

stamp "=== recreate staging from $REF, logs in $LOG_DIR ==="
apply environment/digitalocean/cloud &
environment=$!
{ registry_ready && images; } &
built=$!
wait $environment || { stamp "=== STOPPED: the environment failed ==="; exit 1; }

apply environment/digitalocean/k8s &
addons=$!
apply ledger_service/infra/digitalocean/cloud &
ledger_cloud=$!
apply billing_service/infra/digitalocean/cloud &
billing_cloud=$!
failed=0
for step in $addons $ledger_cloud $billing_cloud $built; do
  wait "$step" || failed=1
done
[ $failed = 0 ] || { stamp "=== STOPPED: a step failed ==="; exit 1; }

tag=$(cat "$LOG_DIR/image-tag")
apply ledger_service/infra/digitalocean/k8s "$tag" || exit 1
apply billing_service/infra/digitalocean/k8s "$tag" || exit 1
doctl kubernetes cluster kubeconfig save boxpp-staging --access-token "$DIGITALOCEAN_TOKEN" > /dev/null 2>&1
stamp "=== ALL CREATED in $(($(date +%s) - start)) s: images $tag; kubectl's context is do-fra1-boxpp-staging ==="
