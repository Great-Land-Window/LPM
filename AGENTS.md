# LPM contributor guidance

## Purpose

This repository will document and eventually implement a replacement controller
for the Lineal Processing Machine (LPM). The legacy sketch is evidence of the
current machine's behavior and wiring; it is not the source of truth for a new
design.

## Source hierarchy

1. Confirmed wiring diagrams, part numbers, and measurements.
2. Decisions recorded in `docs/`.
3. Observed machine behavior and tests.
4. The legacy sketch reviewed in [docs/legacy-review.md](docs/legacy-review.md).

Mark anything below level 1 as provisional when it affects hardware, motion,
or safety.

## Safety-critical changes

- Do not treat a software output as a replacement for the hardwired E-stop or
  safety relay.
- Do not enable a spindle during manual jogging or guided calibration.
- Keep safety behavior explicit in code and documentation. Document the safe
  state, the trigger, the recovery condition, and how it is verified.
- Do not claim that a design is safe, safety-rated, or validated without
  evidence from the applicable hardware review and machine testing.
- Treat tool offsets, beam offsets, soft limits, and clamp-clearance zones as
  configuration that needs traceable verification before machining.

## Firmware and HMI conventions

- Prefer bounded, cooperative state machines. Do not use waits that prevent
  motion monitoring, emergency-state handling, or Ethernet servicing.
- Keep the ClearCore controller responsible for motion and interlocks. The HMI
  requests actions and presents state; it does not directly sequence pin I/O.
- Define a versioned command/status contract before coupling the Qt HMI and the
  firmware. Keep the simulator conformant with the same contract.
- Follow [linear units](docs/requirements.md#linear-units). Use mm externally
  and integer µm for firmware geometry. Label fields with units. Keep motor
  counts in the driver layer and check each legacy value before converting.
- Keep machine-specific values out of source when practical. Store configuration
  with its physical meaning, unit, valid range, and calibration procedure.

## Cross-chat coordination

For work spanning the HMI, API, simulator or ClearCore, read
[docs/coordination.md](docs/coordination.md) before editing shared behavior.
Update the relevant checklist, verification evidence and open questions when
handing off work. Keep the detailed contract in docs/ethernet-api.md.

## Documentation updates

When an implementation or wiring change affects machine behavior, update the
relevant document in `docs/` in the same change. Preserve open questions rather
than filling them with assumptions.

## Before starting development

Check `git status` and recent commits with `git log`. Review relevant changes,
including uncommitted work, before editing files. When earlier chat context
disagrees with the current repository, use the repository as the source of
truth for the current implementation. Preserve other contributors' work and
flag conflicts with previously agreed design decisions.

## Agent commits

Use BerenV's identity for both author and committer on Codex commits in
this repository. Pass `-c user.name="Beren Vonnahme"` and
`-c user.email=beren@enteuxis.org` to Git per command. Leave global Git
settings unchanged. Verify both identities before pushing. Authenticate
pushes as BerenV. Reserve GLW-bot for review. Preserve the authorship of
other contributors' commits.
