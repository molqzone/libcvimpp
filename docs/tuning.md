# Tuning: which parameter belongs to which layer

Three layers, each with exactly one owner. The rule that keeps this honest is
that **the library never reads the process environment** and never owns a
configuration store.

## 1. Build time — geometry, pool sizing, encoding

Anything that changes only when the hardware or the build target changes.

| belongs here | why |
| --- | --- |
| sensor mode / `sensor_cfg.ini` path | fixed by the board |
| `vpss::Output` (size, format, `Fit`, depth) | a pipeline shape, not a knob |
| VB floorplan | derived from the mode; a wrong one fails at `create` |
| `venc::VideoConfig` (bitrate, GOP, rate) | a link budget, decided once |

The board application is free to generate these from YAML (`constexprs:` in
`xrobot.yaml`, as the autoaim BSP does) or to spell them out in code. The
library only sees the structs.

## 2. Construction time — everything else

`camera::Capture::open` and `vi::Vi::open` take the whole configuration and
either build a working pipeline or return an error. There is no "open then
configure" step, so a `Capture` that exists is a pipeline that runs.

## 3. Run time — exposure and white balance only

`vi::Exposure` is the one thing meant to change while the pipeline runs, because
lighting changes while it runs:

```cpp
auto current = capture->exposure();     // what the device holds
current.again = 2048;                   // patch one field
capture->set_exposure(current);         // apply
```

The read-back is not a convenience. A partial update that starts from a copy the
caller has been keeping in step diverges the moment anything else touches the
device, and the previous wrapper had exactly that problem: its application
mirrored the exposure in a member because the library could only write.

`exposure_us == 0` means "AE automatic" in both directions, and automatic white
balance reads as unit gains (1024), which is also the value `set_exposure` reads
as "leave AWB alone".

## What this library does not own

A control channel from outside the process. `visionset` in the BSP writes a
36-byte command into `/tmp` and the application polls it every 200 ms, with a
magic, a version, a flag bitmask, a sequence number and an atomic rename. None of
that belongs to the ISP wrapper, and five of those six mechanisms already exist:

| hand-rolled | already available |
| --- | --- |
| `/tmp/...cmd` file | `LibXR::Database::Key<T>` (flash-backed, versioned) |
| magic + version | the database's storage version |
| flag bitmask + shadow copy | the key *is* the state |
| atomic rename | `Database::Set` |
| sequence number | `LibXR::Topic` ordering |
| 200 ms poll | a topic subscription |

The direction is one key for persistence (`camera/exposure`), one topic for the
change, and `vi::exposure()` for the read-back that fills the acknowledgement
with the truth instead of with what was sent.

## The two failure modes this avoids

- **A library that reads `getenv`.** The previous wrapper treated
  `GUIDANCE_ISP_BIN_BYPASS` as an escape hatch and it became a correctness
  precondition ("without it the VI channel delivers nothing"), invisible in every
  configuration file. It is now unconditional and documented instead.
- **A configuration source that silently does nothing.** `CVI_VB_SetConfig` on an
  initialized floorplan returns success and changes nothing; `VbPools::create`
  now refuses a second live floorplan rather than returning a handle that lies.
