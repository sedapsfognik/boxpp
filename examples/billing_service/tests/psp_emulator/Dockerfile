# The PSP emulator: fake payment providers, account_service and exchange-rate API for billing's
# end-to-end and load tests (README.md). Built from this folder:
#   docker build -t psp-emulator examples/billing_service/tests/psp_emulator
FROM python:3.12-slim AS base

WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY psp_emulator psp_emulator

# The signature tests gate the image, as billing's tests gate billing's.
FROM base AS tester
COPY tests tests
RUN python -m unittest tests.test_signing -v

FROM base AS runtime
COPY --from=tester /app/psp_emulator /app/psp_emulator
RUN useradd -m psp-emulator
USER psp-emulator
EXPOSE 9300
CMD ["python", "-m", "psp_emulator", "/config/settings.json"]
