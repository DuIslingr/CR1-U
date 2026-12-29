Chaos Rings (CR1:U): AMD FSR 4 (Linux and Windows, an AMD GPU of the RX 6000 series or later).
The Linux and Windows downloads come with its files:

  amd_fidelityfx_loader_vk.dll     } AMD's FSR SDK 2.4 (github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK,
  amd_fidelityfx_upscaler_vk.dll   } release v2.4.0: Kits/FidelityFX/signedbin/), MIT: AMD-FSR-SDK-LICENSE.md
  libffx_vk_linux.so               Linux only: ffx-vk-linux (github.com/DuIslingr/ffx-vk-linux, MIT), which
                                   maps AMD's DLLs natively - no Wine

Choose Options > Graphics > Upscaler: FSR 4 (or --upscaler fsr4). The game's log says which FSR
AMD's SDK picked ("FSR 4.1.2: AMD's upscaler from ...").

A build of your own: packaging/fsr4.sh fetches them (fsr4.sh linux|windows <folder>).

Optional:
  amdvkffx64.dll                   AMD Software: Adrenalin Edition 26.10.1 or later (the Windows driver
                                   package; inside the installer: Packages/Drivers/Display/WT6A_INF/B*/).
                                   Not included. The driver's own FSR 4, used instead of the SDK's when it
                                   is here; try it if the game says FSR 4 isn't offered

Without FSR 4 the game's own FSR 3.1 (built from AMD's source) is what it has; nothing else changes.
