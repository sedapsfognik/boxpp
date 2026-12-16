#!/usr/bin/env bash
# Runs billing.js as a Job in the cluster and follows its log to the summary.
#
#   RATE=20 DURATION=3m examples/billing_service/tests/load/run.sh
#
# RATE is flows (fresh players) per second at the plateau, DURATION the plateau (a 30 s ramp on each side);
# PSPS limits the flows (e.g. PSPS=p2pay,payplay), WITHDRAW_PERCENT the approved deposits that withdraw.
# kubectl must point at the cluster; the k8s stack made the secret billing-load.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
NAMESPACE=${NAMESPACE:-billing}
RATE=${RATE:-10}
DURATION=${DURATION:-3m}
PSPS=${PSPS:-}
WITHDRAW_PERCENT=${WITHDRAW_PERCENT:-50}

kubectl -n "$NAMESPACE" create configmap billing-load --from-file=billing.js="$here/billing.js" \
  --dry-run=client -o yaml | kubectl apply -f -
kubectl -n "$NAMESPACE" delete job billing-load --ignore-not-found --wait=true
sed -e "s/__RATE__/$RATE/" -e "s/__DURATION__/$DURATION/" -e "s/__PSPS__/$PSPS/" \
  -e "s/__WITHDRAW_PERCENT__/$WITHDRAW_PERCENT/" "$here/job.yaml" | kubectl apply -f -
phase=
until [[ -n $phase && $phase != Pending ]]; do
  sleep 2
  phase=$(kubectl -n "$NAMESPACE" get pod -l job-name=billing-load -o jsonpath='{.items[0].status.phase}' 2>/dev/null || true)
done
kubectl -n "$NAMESPACE" logs -f job/billing-load
