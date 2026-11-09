# Extending the BPIO FlatBuffers Protocol

> Step-by-step guide to extending BPIO2 — the FlatBuffers-based binary protocol for programmatic USB access to the Bus Pirate.  
> Reference implementation: [`src/binmode/bpio.c`](../../src/binmode/bpio.c), schema: [`bpio.fbs`](../../bpio.fbs)

---

## Overview

BPIO2 is a binary mode (`BINMODE_USE_DIRTYPROTO` in `src/binmode/binmodes.h`) that exposes the Bus Pirate as a programmatic API over the **second USB CDC interface** (`CDC_INTF 1`). Requests and responses are FlatBuffers packets, COBS-framed with a `0x00` delimiter.

Wire stack, host → device:

```
Host Python client → FlatBuffers RequestPacket → COBS encode → 0x00 delimiter
    → USB CDC 1 → dirtyproto_mode() → cobs_decode() → bpio_RequestPacket_verify_as_root()
    → bpio_handlers[packet_type].func() → per-mode handler → flatcc builder
    → send_packet() → cobs_encode() → USB CDC 1 → host
```

| Component | Location | Role |
|-----------|----------|------|
| Schema | `bpio.fbs` (repo root) | Single source of truth for all packet types |
| Generated code | `src/bpio_reader.h`, `src/bpio_builder.h`, `src/bpio_verifier.h` | FlatCC output, **committed to the repo** |
| FlatCC runtime | `src/flatcc/` | Vendored flatcc runtime headers + `builder.c`, `emitter.c`, `verifier.c`, etc. |
| Main dispatcher | `src/binmode/bpio.c` | Read/decode/verify loop, request dispatch, response building |
| Per-mode transactions | `src/binmode/bpio_i2c.c`, `bpio_spi.c`, `bpio_1wire.c`, `bpio_uart.c`, ... | Protocol-specific `DataRequest` execution |
| Shared request struct | `src/binmode/bpio_transactions.h` | `struct bpio_data_request_t` passed to all mode handlers |
| Mode config struct | `src/pirate.h` | `bpio_mode_configuration_t` (speed, data bits, polarity, ...) |
| COBS framing | `src/lib/nanocobs/cobs.h` | `cobs_encode()` / `cobs_decode()` |
| Python client/tooling | Separate repo (see `hacks/flatpy/readme.md`) | Host-side bindings generated from the same `.fbs` |

Size limits defined in `src/binmode/bpio.c`:

```c
#define BPIO_MAX_PACKET_SIZE 640
#define BPIO_MAX_WRITE_SIZE 512
#define BPIO_MAX_READ_SIZE  512
#define BPIO_MAX_COBS_SIZE BPIO_MAX_PACKET_SIZE+((BPIO_MAX_PACKET_SIZE + 254) / 254)
```

---

## Step 1: Understand the Schema (`bpio.fbs`)

The schema lives at the **repo root**, namespace `bpio`. Three request/response pairs are wrapped in union-typed packet tables:

```flatbuffers
union RequestPacketContents {StatusRequest, ConfigurationRequest, DataRequest}

table RequestPacket {
  version_major:uint8;
  minimum_version_minor:uint16; // Minimum version minor for compatibility.
  contents:RequestPacketContents;
}

union ResponsePacketContents {StatusResponse, ConfigurationResponse, DataResponse}

table ResponsePacket{
  error:string; // Error message if any.
  contents:ResponsePacketContents;
}

root_type ResponsePacket;
```

| Request | Response | Purpose |
|---------|----------|---------|
| `StatusRequest` | `StatusResponse` | Query version, modes, PSU, ADC, IO, disk, LEDs (`StatusRequestTypes` enum selects queries) |
| `ConfigurationRequest` | `ConfigurationResponse` | Change mode, PSU, pull-ups, IO pins, LEDs, bootloader/reset/self-test |
| `DataRequest` | `DataResponse` | Bus transaction: start, write bytes, read bytes, stop |

Schema conventions used throughout `bpio.fbs`:

- Every field carries a trailing `//` comment describing units and semantics (`psu_set_mv:uint32; // Set voltage in millivolts`).
- Scalar defaults are declared inline where meaningful: `speed:uint32=20000;`, `psu_set_ma:uint16=300;`, `is_async:bool = false;`.
- Paired booleans for set/clear actions (`psu_enable`/`psu_disable`, `pullup_enable`/`pullup_disable`) — presence-checked on the firmware side.
- Mask + value pairs for partial updates: `io_direction_mask` / `io_direction`.
- Additions are annotated with the protocol version: `is_async:bool = false; // NEW in 2.2: True if this is unsolicited async data`.
- Planned-but-unshipped features stay in the file as comments (see the `BitwiseOps` enum block and the commented `bitwise_ops` field).

The current protocol version is **2.x**: `dirtyproto_mode()` rejects `version_major != 2` and `minimum_version_minor > 2`.

---

## Step 2: Add a Field vs. Add a Table (Backward Compatibility)

FlatBuffers tables are forward/backward compatible **only if you follow these rules**:

| Change | Safe? | Notes |
|--------|-------|-------|
| Append a new field at the **end** of a table | ✅ | Old clients ignore it; old firmware returns the default |
| Add a new table to the **end** of a union | ✅ | Old firmware sees an unknown `contents_type` |
| Give new scalar fields a sensible default | ✅ | e.g. `is_async:bool = false` |
| Reorder or insert fields mid-table | ❌ | Silently corrupts field IDs — never do this |
| Remove or re-type an existing field | ❌ | Breaks every deployed client |
| Change a declared default value | ❌ | Old buffers that omitted the field now decode differently |

Decision guide:

- **Extending an existing operation** (a new config knob, a new status value, a new per-transaction flag) → append a field to the existing table. Example: `is_async` was appended to `DataResponse` in protocol 2.2.
- **A genuinely new operation class** (new semantics, its own response shape) → add a new `table MyRequest {...}` / `table MyResponse {...}` pair and append them to `RequestPacketContents` / `ResponsePacketContents`. Append at the end of the union — union member order assigns the type tag.
- Bump the documented minor version in the field comment (`// NEW in 2.3: ...`) so clients can gate on `minimum_version_minor`.

---

## Step 3: Regenerate the FlatCC Code

**There is no CMake generation step.** The generated headers are created manually with the [`flatcc`](https://github.com/dvidelabs/flatcc) compiler (version 0.6.2 — see the header banner: `/* Generated by flatcc 0.6.2 FlatBuffers schema compiler for C by dvide.com */`) and **committed to the repo**. After editing `bpio.fbs`, regenerate and overwrite the vendored output:

```bash
# from the repo root; requires flatcc 0.6.2 built from https://github.com/dvidelabs/flatcc
flatcc -a -o src bpio.fbs
```

`-a` produces the reader, builder, verifier, and common files. The vendored set that must be refreshed in `src/`:

| File | Contents |
|------|----------|
| `src/bpio_reader.h` | Accessors: `bpio_DataRequest_bytes_read()`, `_is_present()`, vectors |
| `src/bpio_builder.h` | Builders: `bpio_DataResponse_start(B)`, `_add()`, `_end()` |
| `src/bpio_verifier.h` | `bpio_RequestPacket_verify_as_root()` |
| `src/flatbuffers_common_reader.h` / `_builder.h` | Shared FlatBuffers support (regenerate with `flatcc -c` if the flatcc version changes) |

These files are already listed in `src/CMakeLists.txt` (under the `#flatcc test` comment block), so regenerating in place requires **no build-system changes**. Do not hand-edit the generated headers. The flatcc *runtime* under `src/flatcc/` only needs updating if you change flatcc versions.

---

## Step 4: Wire the Handler in `src/binmode/`

### 4a. Request-type dispatch

`dirtyproto_mode()` in `src/binmode/bpio.c` dispatches on the union type tag through a function table:

```c
struct _bpio_function_t {
    uint32_t (*func)(bpio_RequestPacket_table_t packet, flatcc_builder_t *B, uint8_t *buf);
};

const static struct _bpio_function_t bpio_handlers[]={
    [bpio_RequestPacketContents_NONE] = { .func = NULL }, // No handler for unknown packets
    [bpio_RequestPacketContents_StatusRequest] = { .func = status_request },
    [bpio_RequestPacketContents_ConfigurationRequest] = { .func = configuration_request },
    [bpio_RequestPacketContents_DataRequest] = { .func = data_request },
};
```

For a **new request table**, write a handler with the same signature and add one entry here — the `bpio_RequestPacketContents_MyRequest` enum constant comes from the regenerated `bpio_reader.h`.

### 4b. Per-protocol-mode dispatch (for `DataRequest`-style work)

Bus transactions are routed a second time, by the active protocol mode, through `bpio_mode_handlers[]` in `bpio.c`:

```c
typedef bool (*bpio_configure_func_t)(bpio_mode_configuration_t *bpio_mode_config);
typedef uint32_t (*bpio_handler_func_t)(struct bpio_data_request_t *request, flatbuffers_uint8_vec_t data_write, uint8_t *data_read);
typedef uint32_t (*bpio_async_handler_func_t)(uint8_t *data_read);
struct bpio_mode_handlers_t {
    bpio_configure_func_t bpio_configure;
    bpio_handler_func_t   bpio_handler;
    bpio_async_handler_func_t bpio_async_handler;
};
```

| Slot | Called from | Example |
|------|-------------|---------|
| `bpio_configure` | `mode_change_new()` during `ConfigurationRequest` | `bpio_hwi2c_configure()` in `src/mode/hwi2c.c` |
| `bpio_handler` | `data_request()` for each `DataRequest` | `bpio_hwi2c_transaction()` in `src/binmode/bpio_i2c.c` |
| `bpio_async_handler` | `bpio_check_async_data()` every service loop when idle | `bpio_hwuart_async_handler()` (UART only) — pushes unsolicited `DataResponse` with `is_async=true` |

To add BPIO support to a mode with `NULL` slots (e.g. `HW2WIRE`, `DIO`, `INFRARED`): create `src/binmode/bpio_<mode>.c/.h`, implement the transaction function against `struct bpio_data_request_t` (defined in `bpio_transactions.h`), fill in the `bpio_mode_handlers[]` entry, and add the files to `src/CMakeLists.txt`.

### 4c. Reference walkthrough: `DataRequest` end-to-end

1. **Decode request fields** — `data_request()` reads the table with generated accessors, using `_is_present()` for optional vectors:

   ```c
   flatbuffers_uint8_vec_t data_write;
   uint16_t data_write_len = 0;
   if(bpio_DataRequest_data_write_is_present(data_request)) {
       data_write = bpio_DataRequest_data_write(data_request);
       data_write_len = flatbuffers_uint8_vec_len(data_write);
   }
   ```

2. **Populate the shared C struct** handed to mode handlers:

   ```c
   struct bpio_data_request_t request = {
       .debug = bpio_debug,
       .start_main = bpio_DataRequest_start_main(data_request),
       .start_alt = bpio_DataRequest_start_alt(data_request),
       .bytes_write = data_write_len,
       .bytes_read = bpio_DataRequest_bytes_read(data_request),
       .stop_main = bpio_DataRequest_stop_main(data_request),
       .stop_alt = bpio_DataRequest_stop_alt(data_request),
   };
   ```

3. **Build the response in-place** — the read buffer is reserved *inside* the growing flatbuffer, so the mode handler writes directly into it (truncate on error):

   ```c
   bpio_DataResponse_start(B);
   bpio_DataResponse_data_read_start(B);
   uint8_t *data_read = bpio_DataResponse_data_read_extend(B, data_buf_size);
   // ... bpio_handler(&request, data_write, data_read) ...
   bpio_DataResponse_data_read_end(B);
   ```

4. **Wrap in the union + root and transmit**:

   ```c
   bpio_DataResponse_ref_t data_response = bpio_DataResponse_end(B);
   bpio_ResponsePacket_start_as_root(B);
   bpio_ResponsePacket_contents_DataResponse_add(B, data_response);
   bpio_ResponsePacket_end_as_root(B);
   send_packet(B, buf);
   ```

5. **Execute on the bus** — e.g. `bpio_hwi2c_transaction()` in `src/binmode/bpio_i2c.c` drives `pio_i2c_start_timeout()` / `pio_i2c_write_timeout()` / `pio_i2c_read_timeout()` / `pio_i2c_stop_timeout()`, returning non-zero on failure (which becomes `"Protocol request failed"` in `DataResponse.error`).

For a **new field appended to an existing table**, only steps that touch it change: read it with the regenerated `bpio_<Table>_<field>_get()` / `_is_present()` accessor in the relevant handler, and/or emit it with `bpio_<Table>_<field>_add(B, value)`. Follow the pattern used by `configuration_request()`, which presence-checks every optional knob (`bpio_ConfigurationRequest_psu_set_mv_is_present(...)`) and jumps to `config_response_error:` with a static error string on invalid input.

### 4d. Error responses

Top-level failures (bad COBS, failed verify, version mismatch) are reported via `ResponsePacket.error` using `error_response()`. Per-operation failures go in the operation response's own `error` field. Always use `static const char*` messages — they are referenced after the handler returns.

---

## Step 5: COBS Framing and Transport

`dirtyproto_mode()` (registered as the `binmode_service` of the "BPIO2 flatbuffer interface" entry in `src/binmode/binmodes.c`) implements the transport:

1. Accumulate bytes from `tud_cdc_n_read(CDC_INTF, ...)` until a `0x00` COBS delimiter arrives; abort with an error response after a **500 ms timeout** or on buffer overflow (`BPIO_MAX_COBS_SIZE`).
2. Decode **in place** with nanocobs: `cobs_decode(buf, len, buf, sizeof(buf), &decoded_len)`.
3. Verify before touching any field: `bpio_RequestPacket_verify_as_root(buf, sizeof(buf))` — this is what makes malformed host input safe.
4. Check `version_major == 2` and `minimum_version_minor <= 2`.
5. Dispatch via `bpio_handlers[packet_type].func(packet, B, buf)`.

Responses go through `send_packet()`: finalize the flatcc buffer, `cobs_encode()` into the caller's `cobs_buf`, then write in 64-byte chunks with `tud_cdc_n_write(CDC_INTF, ...)` + flush. The `0x00` frame delimiter is produced by the COBS encoding itself.

If a new request type can return more than `BPIO_MAX_READ_SIZE` bytes, you must either chunk at the application level or grow `BPIO_MAX_PACKET_SIZE` — remember `StatusResponse` advertises these limits to clients (`mode_max_packet_size`, `mode_max_write`, `mode_max_read`).

---

## Step 6: Update the Python Client

The host-side tooling is **not in this repo**. `hacks/flatpy/readme.md` states:

> BPIO2 flat buffer tooling and libraries [are now in their own repo](https://github.com/DangerousPrototypes/BusPirate-BPIO2-flatbuffer-interface).

To keep the client in sync after a schema change:

1. Copy the updated `bpio.fbs` to the client repo — the schema file is the contract; firmware and client **must** be generated from the same (or an append-compatible) revision.
2. Regenerate Python bindings with Google's `flatc` (per `docs/testing/test_fixture_pipeline.md`):

   ```bash
   flatc --python bpio.fbs    # produces bpio/ Python package
   ```

3. The client wire protocol mirrors the firmware (see `docs/testing/hil_test_rig.md`): build `RequestPacket` → COBS-encode → append `0x00` → write to the second CDC port; read until `0x00` → COBS-decode → parse `ResponsePacket`.
4. If the firmware now *requires* the new field/table, have the client send `minimum_version_minor` matching the new minor version so old firmware rejects the request cleanly instead of misbehaving.

Because fields are append-only, an updated client talking to old firmware simply gets defaults back — never repurpose this for breaking changes.

---

## Step 7: Build and Test

```bash
cmake -S . -B build_rp2040 -DPICO_SDK_FETCH_FROM_GIT=TRUE
cmake --build ./build_rp2040 --parallel --target bus_pirate5_rev10
```

Flash the `.uf2`, then:

1. Start BPIO with the `binmode` command on the terminal (CDC 0) and select *BPIO2 flatbuffer interface*. It does not lock the terminal (`lock_terminal = false`), so the terminal stays usable for debug output.
2. Enable protocol tracing: `bpio_debug` is driven by `system_config.bpio_debug_enable` and prints `[BPIO]`, `[Data Request]`, `[Config Request]` traces to CDC 0 while you exercise the binary interface on CDC 1.
3. From the host, run the Python client against the second serial port (e.g. `/dev/ttyACM1`) and exercise the new field/request. A `StatusRequest` round trip is the quickest smoke test.
4. For automated coverage, see the HIL fixtures in `docs/testing/hil_test_rig.md` (`test_bpio_status_query`, `test_mode_change_via_bpio`, etc.).

---

## Pitfalls

- **Editing generated headers** — changes to `src/bpio_*.h` are lost on regeneration; all changes start in `bpio.fbs`.
- **Inserting fields mid-table** — reorders FlatBuffers field IDs and silently corrupts decoding for every existing client. Append only.
- **Forgetting `_is_present()`** — scalar getters return the declared default when the field is absent; for "only act if the host asked" semantics (like `psu_set_mv`), presence must be checked explicitly.
- **flatcc vs. flatc confusion** — the firmware uses **flatcc 0.6.2** (C), the Python client uses **Google flatc**. Both consume the same `bpio.fbs`, but the generators and runtimes are unrelated.
- **Blocking in a transaction handler** — `dirtyproto_mode()` runs in the cooperative main loop; use timeouts (see the `pio_i2c_*_timeout()` calls in `bpio_i2c.c`), never spin forever.
- **Non-static error strings** — error messages are referenced after the enclosing scope; the dispatcher pattern uses `static const char *msg = "..."` for a reason.
- **Exceeding size limits** — the flatbuffer (640 B) and read/write payloads (512 B) are hard caps; `data_request()` rejects oversize reads with `"Data read size too large"`.

## Checklist

- [ ] Edit `bpio.fbs`: append field(s) or append new table(s) to the union(s), with `// NEW in 2.x` comments
- [ ] Regenerate `src/bpio_reader.h`, `src/bpio_builder.h`, `src/bpio_verifier.h` with flatcc 0.6.2 and commit them
- [ ] New request type: add handler + `bpio_handlers[]` entry in `src/binmode/bpio.c`
- [ ] New mode support: create `src/binmode/bpio_<mode>.c/.h`, register in `bpio_mode_handlers[]`, add to `src/CMakeLists.txt`
- [ ] New field: read via `_get()`/`_is_present()` and/or emit via `_add()` in the relevant handler
- [ ] Sync `bpio.fbs` to the BPIO2 client repo and regenerate Python bindings with `flatc --python`
- [ ] Build both `build_rp2040` and `build_rp2350` targets; test over CDC 1 with debug tracing on CDC 0

## Related Documentation

- [binary_mode_guide.md](binary_mode_guide.md) — Binary mode lifecycle and registration
- [new_mode_guide.md](new_mode_guide.md) — Adding protocol modes (prerequisite for new `bpio_handler`s)
- [../../docs/testing/hil_test_rig.md](../../docs/testing/hil_test_rig.md) — BPIO2 Python client and HIL tests
- [../../docs/testing/test_fixture_pipeline.md](../../docs/testing/test_fixture_pipeline.md) — Client wire-protocol details, `flatc --python`
- Schema: [`bpio.fbs`](../../bpio.fbs); dispatcher: `src/binmode/bpio.c`; shared structs: `src/binmode/bpio_transactions.h`, `src/pirate.h` (`bpio_mode_configuration_t`)
- Python tooling repo: [BusPirate-BPIO2-flatbuffer-interface](https://github.com/DangerousPrototypes/BusPirate-BPIO2-flatbuffer-interface)
