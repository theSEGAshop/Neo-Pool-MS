Adapter firmware with Neo-Pool SMS support
==========================================

- `npl_adapter_npsm.uf2`: a Pico 2 W firmware (two-slot layout, as the link page's), built from the adapter's
  `mdmc-radio` branch (radio firmware 15, with MSMC) plus Neo-Pool SMS's game link. It has no Wi-Fi settings in it.
  The link page adds those when it makes your adapter's file, so the usual way to get it onto an adapter is
  through the page, once the page serves this firmware.
- `adapter_npsm.patch`: the changes to the branch (`git apply` from the repository's top folder). It goes
  together with the three new files in `adapter/`: `npsm.c`, `npsm.h` and `npsm_proto.h`.

The changes:
- the sniff that spots MSMC's hello also spots `NPSM` and runs `npsm_core1`
- the link interrupt calls a handler (MDMC's or Neo-Pool SMS's)
- the bridge has two taps, so the room's frames reach `npsm.c` while a Master System is linked

The Mega Drive game and the radio work as before.
