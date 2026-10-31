# Agent Prompt: Add HDUART (Half-Duplex UART) Documentation to BPIO2 Docs

## Task

Add a new "HDUART Data" section to the BPIO2 protocol documentation page, following the exact same pattern as the existing "UART Data" section. The HDUART section should be placed immediately AFTER the "UART Data" section and BEFORE the "LED Data" section.

## Where to Find the Page

The BPIO2 docs page is at: `docs/binmode-reference/protocol-bpio2` (likely an `index.md` or similar file in the docs site source). Find the file that contains the "UART Data" section by searching for `### UART Data` or `BPIOUART`.

## What HDUART Is

Half-duplex UART (HDUART) is a single-wire UART mode. Unlike full-duplex UART which has separate TX and RX pins, HDUART uses a single RXTX pin for both transmit and receive. This is useful for protocols like:
- LIN bus
- One-wire serial devices
- Single-wire debug interfaces
- Half-duplex RS-485 (with external transceiver)
- Smart card interfaces

Pin mapping:
- RXTX: Combined receive/transmit pin (single wire)

## Key Differences from Full-Duplex UART

The HDUART BPIO handler is nearly identical to UART but with these differences:

1. **Mode name**: `'HDUART'` (not `'UART'`)
2. **No flow control**: HDUART has no `flow_control` parameter
3. **No signal inversion**: HDUART has no `signal_inversion` parameter  
4. **Single pin**: Only uses one RXTX pin instead of separate TX and RX
5. **PIO-based**: Uses RP2040/RP2350 PIO peripheral for half-duplex operation
6. **Python class name**: `BPIOHDUART` (imported from `bpio_hduart`)

## Configuration Parameters

The `configure()` method accepts:

| Parameter | Type | Default | Description |
|-----------|------|---------|-------------|
| speed | int | 115200 | Baud rate in bps |
| data_bits | int | 8 | Number of data bits, 5-8 |
| parity | bool | False | Enable even parity (True) or no parity (False) |
| stop_bits | int | 1 | Number of stop bits, 1 or 2 |
| async_callback | function or None | None | Optional callback for async data |
| **kwargs | | | Additional config (psu_enable, pullup_enable, etc.) |

Note: `flow_control` and `signal_inversion` are NOT available for HDUART (unlike full-duplex UART).

## Operations

These are identical to UART:

| Method | Args | Description |
|--------|------|-------------|
| write(data) | data (bytes or list) | Write bytes to HDUART |
| transfer(write_data, read_bytes) | write_data (bytes or list), read_bytes (int, optional) | Combined write/read with 1 second read timeout |
| read_async(clear_buffer) | clear_buffer (boolean) | Read accumulated async data from buffer (buffered mode only) |

## Async Data Monitoring

HDUART supports asynchronous data monitoring, identical to full-duplex UART:
- Async monitoring starts automatically when `configure()` is called
- Two modes: **buffered** (default, use `read_async()`) and **callback** (provide `async_callback` to `configure()`)
- The Bus Pirate firmware polls for unsolicited RX data and sends it as `DataResponse` packets with `is_async=true`

## Documentation Structure to Follow

Copy the exact structure from the "UART Data" section. It has:

1. **Introductory paragraph** — describe what HDUART is and how it differs from UART
2. **Features** — bullet list
3. **Configuration** — table of `configure()` parameters
4. **HDUART Operations** — table of methods
5. **Basic Configuration** — code example
6. **Synchronous Data Transfer** — code example with `transfer()`
7. **Asynchronous Data Monitoring** — info box explaining the two modes
8. **1. Buffered Mode** — code example
9. **2. Callback Mode** — code example

## Code Examples to Include

### Basic Configuration
```python
from pybpio.bpio_client import BPIOClient
from pybpio.bpio_hduart import BPIOHDUART
client = BPIOClient('COM35')
hduart = BPIOHDUART(client)
hduart.configure(speed=115200, data_bits=8, parity=False, stop_bits=1)
```

### Synchronous Data Transfer
```python
response = hduart.transfer(b"Ping", read_bytes=4)
if response and 'data_read' in response:
    print(response['data_read'])
```

Info box: Use a loop-back connection on the RXTX pin to test from a single Bus Pirate.

### Buffered Mode
```python
hduart.configure(..., async_callback=None)  # No callback (default)
# ...send data from another device...
time.sleep(1)
data = hduart.read_async()
if data:
    print("Async RX:", data)
```

### Callback Mode
```python
def on_hduart_data(data):
    print("Received:", data)

hduart.configure(..., async_callback=on_hduart_data)
# Callback is called automatically when data arrives
```

## Also Update

1. **Table of Contents / Navigation**: If the page has a manually maintained TOC or sidebar entries, add "HDUART Data" between "UART Data" and "LED Data"
2. **Page anchors**: Following the existing pattern, the section anchor should be `#hduart-data`

## Python Library File

The Python class `BPIOHDUART` lives in `python/pybpio/bpio_hduart.py` in the BusPirate-BPIO2-flatbuffer-interface repo. It follows the exact same pattern as `bpio_uart.py` but:
- Sets `kwargs['mode'] = 'HDUART'`
- Only includes `speed`, `data_bits`, `parity`, `stop_bits` in `mode_configuration` (no `flow_control` or `signal_inversion`)
- Has the same async monitoring infrastructure (buffered + callback modes)
- Class name is `BPIOHDUART`
