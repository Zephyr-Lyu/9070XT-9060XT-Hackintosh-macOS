# Frame-dump readers

Python scripts that read what the Metal driver's debug recording switches write to `/private/var/tmp/n48m-frames/<pid>/`
(switches: `docs/DEBUG-SWITCHES.md`; the recording switches need a file made by root, `sudo touch /private/tmp/<switch>`).

| Script | Reads |
|---|---|
| `frame.py index.txt` | one frame of a frame dump, pass by pass (which texture each pass reads and writes) |
| `fd2png.py out.png file.raw...` | a contact sheet of dumped textures |
| `probeseq.py <dir> <command buffer> [texture]` | the pixel-probe dumps of one command buffer: which draws changed the rectangle |
| `passtime.py passtime.txt` | pass timing: frames per second, GPU busy share, the most expensive passes |
| `samplethreads.py sample.txt` | a `sample <pid>` report summarised per thread |
| `spv*.py`, `mkmetallib.py` | SPIR-V and metallib helpers for dumped shaders |

They use only the Python standard library.
