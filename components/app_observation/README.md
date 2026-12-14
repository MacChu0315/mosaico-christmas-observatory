# app_observation

Portable C11 state model for the crank-driven Christmas observatory. It owns
observation progress, encounter sequencing and phase timers. It has no dependency
on GSP, ESP-IDF headers, FreeRTOS, motor control, display code or a clock source.
The device and host adapters supply the same cumulative encoder samples and
elapsed time; the renderer consumes value snapshots.

## Ownership and errors

One caller owns each opaque `app_observation_t`. Create copies the configuration
and allocates one context. Update, bind, reset and snapshot calls never allocate,
block or perform I/O. Destroy frees the context and clears the caller's pointer;
repeated destruction of an already-NULL pointer succeeds. A NULL pointer to that
pointer is an error. No API is thread-safe or ISR-safe: serialize calls on one
owner loop, including snapshot reads, and stop all users before destruction.

`app_observation_create()` requires an output slot initialized to NULL. A second
create into a live slot fails without overwriting or leaking the existing model.
A NULL configuration selects the defaults. Non-NULL configurations must have
all four timing and count fields greater than zero. Errors are `APP_OBSERVATION_INVALID_ARGUMENT`,
`APP_OBSERVATION_NO_MEMORY` and `APP_OBSERVATION_COUNT_RANGE`; successful calls
return `APP_OBSERVATION_OK`. Failed operations preserve the model and output
arguments. Reset restores asteroid round zero, zero zoom and zero timers, and
unbinds the encoder while retaining configuration. Reset is repeatable.

Encoder samples are signed, cumulative 64-bit counts, already unwrapped by the
platform. Forward motion is positive. Samples must be at least
`INT64_MIN + counts_per_observation`: this reserves enough room for the exact
return target. A smaller count is rejected before changing any state or timer.
The full remaining signed range is supported without signed subtraction overflow.
An encoder discontinuity or reconnect must use `app_observation_bind_encoder()`
to rebase the coordinate without changing zoom, encounter or elapsed time. The
first update after create/reset also binds without moving zoom.

## Phases and time

| Phase | Encoder behavior | Exit |
| --- | --- | --- |
| `OBSERVE` | Positive deltas increase zoom, negative deltas reduce it; clamp to the configured range. No motion holds zoom indefinitely. | Reaching maximum starts `REVEAL`. |
| `REVEAL` | Extra forward turns hold maximum zoom. A manual reversal of four counts starts shrinking immediately, including those first counts. | Reverse by hand, or wait for the reveal duration and `return_authorized`. A full reversal in one sample goes straight to `SETTLE`. |
| `RETURN` | Only actual negative deltas reduce zoom. Positive deltas and elapsed time cannot move zoom. | Reaching zero starts `SETTLE`. |
| `SETTLE` | Keep zero zoom and keep sampling the encoder baseline. | Settling duration has elapsed. Begin the next round in `OBSERVE`. |

The default maximum is 2520 counts (three turns at 840 counts per turn).
Without manual reversal, asteroids spin continuously and stay at maximum for at least 3500 ms.
Santa receives 1750 ms of visible gift animation from 68% target depth, with any
remainder played at the peak before the 5000 ms greeting. The astronaut
plays for 8000 ms. Cat, snail and mouse play for 7500 ms. Settling takes 700 ms.

Round zero always shows the original asteroid. The first rare discovery is Santa
on the second or third round. A rare draw has a 24% chance on eligible rounds,
and always leaves one common round before the next opportunity. Each category
draws without replacement and excludes the previous ID on refill.
Reset repeats the configuration seed. The board supplies a random seed at startup.

Each round derives its own peak offset (up to 32 px per axis) and apparent
target depth from the seed and round index, independently of the discovery
draws. The difference from encoder zoom peaks at mid-travel (up to 0.08)
and vanishes at both ends. Outward and return motion use the same mapping.

`elapsed_ms` is the elapsed interval since the preceding update, provided by the
adapter, not an absolute timestamp. A snapshot's phase and total elapsed times
are 64-bit milliseconds and saturate at `UINT64_MAX`. The elapsed interval is
credited to the phase active at entry. A transition occurs at the current sample
and resets `phase_elapsed_ms` to zero. There is at most one phase transition per
update; surplus time is not carried into a newly started reveal/return/settle.
Thus one delayed frame cannot skip an encounter. Total time still includes the
whole supplied interval. A zero-duration update is allowed for immediate input
or authorization changes.

## Return request and platform permission

`return_requested` becomes true when a reveal has played its minimum duration,
even while permission is absent, and stays true in `RETURN`. It is a request,
not proof that the user released the handle and not authorization to run a motor.
`return_authorized` gates the timed transition. Manual reversal requires no motor permission. In `RETURN`,
the model always follows actual reverse encoder movement, including manual
movement; it does not command hardware or synthesize progress.

The platform must gate every motor command or simulated return step with its
current permission and check that the model has entered `RETURN`. If the user
holds the handle or the motor stalls, no reverse encoder change means no visual
return, regardless of elapsed time. Zero velocity alone must not authorize return.

The current target is `last_encoder_count - zoom_counts`. All phases consume the
latest sample, even when progress is clamped or temporarily ignored. Extra turns
at maximum therefore move the target coordinate without increasing visual zoom;
the subsequent return needs only the effective zoom distance. Positive movement
during `RETURN` is likewise consumed without increasing zoom. Adapter code should
read the current target instead of retaining a stale target from reveal entry.

## Minimal use

```c
app_observation_t *model = NULL;
app_observation_status_t status = app_observation_create(NULL, &model);
if (status != APP_OBSERVATION_OK) {
    return status;
}

/* First sample binds at the actual encoder coordinate; it produces no zoom. */
status = app_observation_update(model, encoder_count, 0, false);
/* On each owner-loop tick, update with measured elapsed time and permission. */
if (status == APP_OBSERVATION_OK) {
    status = app_observation_update(model, encoder_count, elapsed_ms, allowed);
}
app_observation_snapshot_t snapshot;
if (status == APP_OBSERVATION_OK) {
    status = app_observation_get_snapshot(model, &snapshot);
}
/* Render only after successful snapshot; stop all users before destruction. */
(void)app_observation_destroy(&model);
```

The application entry point composes this model with its display and platform
adapters. ESP-IDF discovers this standalone component through its CMake file;
native behavior tests compile the identical source directly:

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic \
  -Icomponents/app_observation/include \
  components/app_observation/app_observation.c tests/test_observation.c \
  -o /tmp/test_observation
/tmp/test_observation
```
