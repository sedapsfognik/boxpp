#!/bin/bash
# Composes billing's spec with the ledger's (as cmake/BillingProtocol.cmake does) into a scratch folder
# and runs boxpp's generators on it: models, enums, types, the settings model, the service and every client. Prints only
# errors; exit 1 when a generator fails. No Docker, no compiler: a quick check of the YAML.
#   examples/billing_service/scripts/check-spec.sh [scratch dir]
set -u
HERE="$(cd "$(dirname "$0")/.." && pwd)"
BOXPP="$HERE/../../tools/boxpp"
OUT="${1:-$(mktemp -d)}"
rm -rf "$OUT/spec" "$OUT/gen"; mkdir -p "$OUT/spec" "$OUT/gen"
python3 - "$HERE" "$OUT/spec" <<'PY' || exit 1
import glob, os, shutil, sys
here, out = sys.argv[1], sys.argv[2]
own, led = here + "/protocol/spec", here + "/../ledger_service/protocol/spec"
seen = {}
bad = False
for tree in (own, led):
    for kind in ("models", "enums", "types"):
        for f in glob.glob(f"{tree}/{kind}/**/*.yaml", recursive=True):
            rel = os.path.relpath(f, tree); name = os.path.basename(f)
            # An imported service's own settings are its own (as cmake/BillingProtocol.cmake skips them).
            if tree == led and kind == "models" and rel.startswith(os.path.join("models", "settings") + os.sep): continue
            # Flatten as cmake/BillingProtocol.cmake does: enums to the root, models to their first-level folder.
            parts = rel.split(os.sep)
            if kind == "enums": rel = os.path.join("enums", name)
            elif kind == "models" and len(parts) > 3: rel = os.path.join("models", parts[1], name)
            key = (kind, name)
            if key in seen:
                print(f"DUPLICATE {kind} {name}: {seen[key]} and {f}"); bad = True
            seen[key] = f
            dst = os.path.join(out, rel); os.makedirs(os.path.dirname(dst), exist_ok=True); shutil.copy(f, dst)
for kind in ("service", "clients"):
    for f in glob.glob(f"{own}/{kind}/**/*.yaml", recursive=True):
        dst = os.path.join(out, os.path.relpath(f, own)); os.makedirs(os.path.dirname(dst), exist_ok=True); shutil.copy(f, dst)
os.makedirs(out + "/clients", exist_ok=True)
for f in glob.glob(f"{led}/service/*.yaml"): shutil.copy(f, out + "/clients/")
sys.exit(1 if bad else 0)
PY
cd "$OUT/spec"
fail=0
run() { local log; log=$("$@" 2>&1); local rc=$?; if [ $rc -ne 0 ]; then echo "FAILED: $*"; echo "$log" | grep -v "Generated\|✓" | tail -20; fail=1; fi; }
run "$BOXPP" types types -o "$OUT/gen/types" --namespace billing_api
run "$BOXPP" enums $(find enums -name "*.yaml") -o "$OUT/gen/enums" --namespace billing_api
run "$BOXPP" models $(find models -name "*.yaml" -not -path "*/http_headers/*") -o "$OUT/gen/models" --namespace billing_api
run "$BOXPP" service-settings service/BillingService.yaml -o "$OUT/gen/models" --namespace billing_api
run "$BOXPP" service service/BillingService.yaml -o "$OUT/gen/service" --namespace billing_api
for c in clients/*.yaml; do run "$BOXPP" cpp-client "$c" -o "$OUT/gen/clients" --models models --namespace billing_api; done
[ $fail -eq 0 ] && echo "spec OK ($OUT/gen)"
exit $fail
