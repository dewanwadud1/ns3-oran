# Exact getter reuse implementation

The two top-level .cc/.h files are the production patch: replace model/oran-cmm-conflict-triage-nr.cc and add model/grasp-cycle-repository.h in the frozen module. The existing CMM public header/class layout is unchanged. The new internal header uses the existing installed ns3/oran-data-repository.h. Build the module and scenario against the documented ns-3.42/NR/ONNX environment. This source variant changes call-local data access, not policy equations/models/action spaces.

timing-only/ is the instrumented version used for stage/inference/total measurements. It retains the same class layout. The internal cache flag can be disabled by the benchmark --snapshot=0 for diagnostic comparisons; --profile=1 enables diagnostic query/function clocks. Formal timings use --snapshot=1 --profile=0. All cache setup/teardown and original getter misses are within the total Filter boundary. Context is refreshed per call, including two calls at identical simulation time; full positional-query arguments are part of cache keys.

The state is immutable during a synchronous ns-3 Filter call. This is not an SQLite transaction or a concurrency mechanism; concurrent deployment needs equivalent consistent snapshot semantics. It does not align timestamps across independently reported feature types.

The controlled-input regression passed192 paired cycles. Ten of11 radio pairs match; the initial-telemetry LSTM9403 mismatch is retained with an identical unchanged-reference repeat. Do not call every radio trajectory identical or the full historical campaign replayed. All artifacts/protocols are versioned; benchmark/helper scripts retain local build paths. No public release or verified clean external rebuild is claimed.
