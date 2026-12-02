# NaBootloader

- Keep the portable C core independent of processor, SDK, transport, filesystem,
  network configuration and image format.
- Keep processor-specific reset, boot, flash and layout publication in platform
  ports. A board profile supplies physical flash geometry and the fixed ranges
  needed to boot the service firmware and recover its metadata.
- Keep USB, HTTP, Wi-Fi, UF2 and filesystem support in independently selected
  modules. Use existing shared Wi-Fi infrastructure through a platform adapter.
- Test bounds, fixed ranges and retained data before adding a mutating operation.
  Never perform a layout migration on a connected board without checking its
  actual flash map and verifying recovery on that target.
- Maintain English Markdown as `name.md` and Russian Markdown as `name.ru.md`
  with readable source wrapping.
