# Troubleshooting

## AppImage fails with `libfuse.so.2: cannot open shared object file`

Runtime mounting requires `fuse2` (`libfuse.so.2`), which is not installed by default on some distributions (including Arch and CachyOS). Either run with extraction mode:

```bash
./llgss-0.1.0-x86_64.AppImage --appimage-extract-and-run
```

or install `fuse2`:

```bash
# Arch / CachyOS
sudo pacman -S fuse2
```

## Windows fails to launch with missing `VCRUNTIME140.dll` / `MSVCP140.dll`

Install the [Microsoft Visual C++ 2015–2022 Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe) and retry launching `ghostdmi.exe` (`llgss.exe` on `v0.1.0`).

## LG webOS shows `profile-level-id=64001f` or `4d001f` under `auto`

This is expected under `level-asymmetry-allowed=1`: the TV advertises Level 3.1 as its send capability while GHostDMI negotiates High/Main Level 4.2 for receiving. If Main or High fails to decode on your specific TV firmware, select **Baseline L4.2 (`42e02a`)** in the Host Control UI or pass `--profile 42e02a`.

## Windows dual-GPU laptop (AMD/Intel iGPU + NVIDIA dGPU)

`FFmpegVideoEncoder` checks the adapter PCI vendor ID before invoking `AV_HWDEVICE_TYPE_D3D11VA` and switches cleanly to CPU NV12 staging when the capture adapter vendor does not match the encoder backend. You can pass `--force-shm` to force CPU staging from frame 1.

## Non-RFC1918 LAN or hotspot IP blocked

`--lan-only` allows loopback and RFC1918 ranges (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`) by default. On other local subnets (`/16`–`/32`), uncheck **Restrict to Home Network** in the Control UI or pass `--allow-non-lan`. Wildcards (`0.0.0.0/0`, `/8`) remain rejected by `ghostdmi-firewall.sh`.

## Windows cursor or desktop updates

`DxgiVideoCapture` composites hardware cursors (`COLOR`, `MASKED_COLOR`, `MONOCHROME`) and caches desktop frames for mouse-only updates.

## Black screen or `0 fps` on Wayland

Check `[ghostdmi][pw-video]` logs for format/modifier negotiation and verify that an active monitor or window was selected in the XDG ScreenCast portal prompt.

## DMA-BUF vs SHM on NVIDIA

Direct `AV_PIX_FMT_DRM_PRIME` zero-copy targets `h264_vaapi` (AMD/Intel/Mesa). On proprietary NVIDIA (`h264_nvenc`) or `libx264`, GHostDMI falls back to `MemFd`/SHM → `NV12` without hard-linking `libcuda`.

## High latency on Wi-Fi

Lower the target bitrate (for example, `--bitrate-kbps 10000`) and inspect `jb XXms` in the viewer HUD (`m` key). Wired Ethernet is recommended for consistent frame delivery.

## Stale Linux firewall rules after a hard kill

If the daemon is killed abruptly while `GHOSTDMI-MANAGED` `ufw` rules are active, remove only those rules and confirm clean status:

```bash
sudo ./scripts/linux/ghostdmi-firewall.sh down
sudo ./scripts/linux/ghostdmi-firewall.sh status
```
