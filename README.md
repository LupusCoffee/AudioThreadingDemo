# Threaded Game Audio Demo

A small C++ program that imitates the sound system of a game, built to show
multi-threaded audio programming without an engine doing the work.

Video of the program running: [media/demo.mp4](media/demo.mp4)

You press keys that stand for game events. Three threads turn them into sound,
and the window shows what each thread is doing while it happens.

| Key | Game event | What you hear |
| --- | --- | --- |
| W | kick | a short sound |
| E | snare | a short sound |
| R | enemy spotted | calm music fades into chase music |
| T | enemy dead | chase music fades back into calm music |
| O (hold) | overload | about 120 000 messages per second are thrown at the audio thread |

The glitch counter at the bottom is a real measurement. It goes up whenever
music was not ready in time, or whenever the audio thread needed longer to mix
a piece of sound than that piece lasts.

## Test

`MailboxTest` sends forty million numbered items between two threads and checks
that every one arrives exactly once and in order.

## Build and run (Windows)

```
cmake -S . -B build
cmake --build build --config Release
build\Release\MailboxTest.exe
build\Release\AudioThreadingDemo.exe
```

The music is streamed from `music/calm` and `music/chase`, and the sound effects are loaded
from `sounds/kick` and `sounds/snare` (`.wav`, `.flac` or `.mp3`).

## Files

| File | What it is |
| --- | --- |
| `src/Mailbox.h` | the lock-free mailbox |
| `src/GameThread.*` | input events to audio messages |
| `src/MusicStreamThread.*` | reads music from disk ahead of time |
| `src/AudioThread.*` | mixing, crossfading, glitch measurement |
| `src/Display.*` | the window |
| `src/Shared.h` | the messages, the mailboxes and the shared counters |
| `src/SoundBank.*` | loads the kick and snare sounds into memory |
| `src/main.cpp` | starts and stops everything in the right order |
| `tests/MailboxTest.cpp` | the stress test |
| `third_party/miniaudio.h` | [miniaudio](https://miniaud.io), used for sound output and reading music files |
