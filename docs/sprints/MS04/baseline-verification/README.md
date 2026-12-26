# MS-04 Baseline Verification Evidence (WP-00)

Raw transcripts of the existing verification suite executed against
baseline tag v-M-03.4 before any MS-04 source modification.

Targets captured:
- boot-verify          (BIOS boot + subsystem markers)
- uefi-verify          (UEFI/OVMF boot + subsystem markers)
- exception-verify     (controlled #PF suite, MS-02.4)
- stack-guard-verify   (controlled stack-guard #PF suite, MS-03.4)

All four suites PASSED at baseline. These transcripts are the reference
against which MS-04 regression runs will be compared.
