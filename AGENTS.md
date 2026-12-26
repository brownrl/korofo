# KoRoFo development

## Project scope

KoRoFo is a personal, open source hobby project for one owner and one device. The goal is to make the bike computer enjoyable and useful for its owner. Public sale or production is only a possibility if the owner decides to pursue it someday.

Work directly on the firmware and the owner's device when requested. There is no customer release process. Do not prepare firmware update packages, distribution patches, migration guides or support procedures for hypothetical users. Dependency patches needed to build or run the firmware are fine.

## Development

- Work in the existing checkout. Do not create or use Git worktrees.
- Read [BASELINE.md](BASELINE.md) before changing firmware. Preserve the working map, status bar, GPS movement and TF card cache described there.
- Use the baseline checklist as a reference for relevant checks. Record meaningful changes and any checks performed in the baseline.
- Build and flash the owner's device when requested. There is no need to back up the firmware on the device. LilyGO's factory firmware is available if needed.
- Keep documentation practical and up to date for the owner's current workflow.
