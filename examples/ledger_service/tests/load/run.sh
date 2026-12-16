#!/usr/bin/env bash
# Runs operations.js as a Job in the cluster and follows its log to the summary.
#
#   RATE=50 DURATION=3m examples/ledger_service/tests/load/run.sh
#
# RATE is flows per second at the plateau, DURATION the plateau (a 30 s ramp on each side).
# kubectl must point at the cluster; the secret ledger-load must hold the keys admin and public.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
NAMESPACE=${NAMESPACE:-ledger}
RATE=${RATE:-50}
DURATION=${DURATION:-3m}

kubectl -n "$NAMESPACE" create configmap ledger-load-ops --from-file=operations.js="$here/operations.js" \
  --dry-run=client -o yaml | kubectl apply -f -
kubectl -n "$NAMESPACE" delete job ledger-load-ops --ignore-not-found --wait=true
sed -e "s/__RATE__/$RATE/" -e "s/__DURATION__/$DURATION/" "$here/job.yaml" | kubectl apply -f -
phase=
until [[ -n $phase && $phase != Pending ]]; do
  sleep 2
  phase=$(kubectl -n "$NAMESPACE" get pod -l job-name=ledger-load-ops -o jsonpath='{.items[0].status.phase}' 2>/dev/null || true)
done
kubectl -n "$NAMESPACE" logs -f job/ledger-load-ops
