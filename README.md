# Random Audio Tools & ASIO (RATA) 🐀

![Status](https://img.shields.io/badge/Status-Perpetually%20Experimental-EAB308?style=flat-square)
![Platform](https://img.shields.io/badge/Platform-Windows-555555?style=flat-square)
![Language](https://img.shields.io/badge/Language-C99-00599C?style=flat-square)
![License](https://img.shields.io/badge/License-MIT-EAB308?style=flat-square)
![Roadmap](https://img.shields.io/badge/Roadmap-What%20Roadmap%3F-555555?style=flat-square)

*Somewhere between curiosity and questionable engineering decisions.*

## What is RATA?

RATA is my personal playground for audio processing, routing, digital signal processing, and whatever else I feel like experimenting with.

Originally born from ideas explored in [Light Audio Driver (LAD)](https://github.com/alvin-wrn/lad), RATA has gradually evolved into a more flexible audio environment where devices, applications, ASIO buses, and processing tools coexist within a single customizable workspace.

It's both a functional audio tool and a place for me to explore ideas without worrying too much about what a conventional audio application is supposed to be.

## It actually started with the interface

Interestingly enough, my main motivation for creating RATA wasn't an audio-related limitation.

I simply wanted a workspace that I genuinely enjoyed looking at and using.

I wanted to be able to hide every unnecessary panel, leaving nothing but the routing map, its nodes, and their connections.

A place where I could organize my audio, play my instruments, listen to music, and experiment without having controls constantly occupying my screen.

That's why RATA puts the canvas at the center of the experience.

The device library and configuration inspector can be hidden whenever they aren't needed. The background, its opacity, the grid, and the overall theme can be customized to make the workspace feel more personal.

There is even a light theme, for those brave enough to use one.

![RATA Workspace](assets/rata-workspace.jpg)

## Audio without unnecessary restrictions

RATA treats audio sources and destinations as nodes within a visual routing environment.

Physical devices, individual applications, loopbacks, and ASIO buses can be connected, combined, processed, and distributed through virtual cables.

Rather than forcing every source to follow the same configuration, RATA gives individual nodes their own processing controls and audio settings where applicable.

The idea is simple: let the user decide where the audio goes and what happens to it along the way.

## A little bit of everything

RATA currently explores several areas of audio technology:

- Flexible audio routing and signal distribution.
- Native ASIO and WASAPI integration.
- Individual application audio capture.
- Custom audio buses.
- Real-time digital signal processing.
- Pitch shifting and automatic pitch correction.
- MIDI-driven audio and pitch transformations.
- Interactive musical control through MIDI devices and computer keyboards.
- Spectral, dynamic, and modulation processing.
- Parallel processing through independent Dry/Wet controls.
- Workspace customization.

This is not intended to be a definitive feature list.

By the time you read this, there might already be something else in there.

Some of these experiments are genuinely useful.
Others exist because I wanted to hear what would happen.

I'll let you decide which is which.

## The DSP side of things

RATA builds upon the custom real-time pitch-shifting engine originally developed for LAD, while providing a space to experiment with additional audio processing techniques.

The project explores everything from pitch and frequency estimation to equalization, dynamics processing, modulation, signal analysis, and creative musical transformations.

Audio processing can also interact with musical data, allowing MIDI files, external MIDI controllers, and even a regular computer keyboard to influence the way incoming audio is transformed in real time.

I particularly enjoy experimenting with alternative approaches to DSP problems, especially when there is an opportunity to improve responsiveness, efficiency, or the natural character of the resulting audio.

Sometimes the goal is to solve an actual audio-related problem.

Sometimes it's just to find out whether I can make someone on YouTube sing a MIDI file.

Both are equally valid reasons to experiment.

## Lightweight, native, and mostly questionable

RATA follows the same general development philosophy as LAD:

- Written in C.
- Native Windows APIs.
- Direct control over audio processing.
- Minimal reliance on external frameworks.
- Performance-conscious implementation.

I enjoy understanding what happens underneath the abstractions and building things from the ground up whenever it makes sense.

Sometimes that means finding a simpler solution.

Sometimes that means spending several hours implementing something that probably already exists somewhere.

Either way, I usually learn something interesting.

## Download

Precompiled binaries, when available, can be found in the repository's [bin directory](https://github.com/alvin-wrn/rata/tree/main/bin).

You can also download the entire repository:

[Download RATA as ZIP](https://github.com/alvin-wrn/rata/archive/refs/heads/main.zip)

Keep the distributed files together, as the application may require its accompanying ASIO driver binaries.

## Building from source

RATA is developed for Windows using C and native system APIs.

Clone the repository:

    git clone https://github.com/alvin-wrn/rata.git
    cd rata

The repository includes a Windows build script:

    build.bat

Refer to the build script for the current compiler requirements, paths, and generated binaries.

As RATA is an experimental project, its build process and internal structure may evolve over time.

## What comes next?

Whatever happens to catch my attention.

RATA doesn't have a fixed roadmap, a permanent feature list, or a particular destination it needs to reach.

Some experiments may become permanent additions. Others might be rewritten, removed, or eventually become independent projects.

Some features might solve actual problems.

Others might exist simply because I wondered whether something was possible.

Not every idea needs to become a product, and not every experiment needs to have a practical purpose.

That's what RATA is for.

## Related projects

### Light Audio Driver (LAD)

A lightweight ASIO driver with visual audio routing and an integrated custom pitch-shifting engine.

https://github.com/alvin-wrn/lad

### LAD Pitch

The original LAD pitch-shifting engine adapted into an independent VST3 plugin.

https://github.com/alvin-wrn/lad_pitch

## A small disclaimer

RATA is an actively evolving experimental project.

Things may work beautifully, behave unexpectedly, or break in spectacularly creative ways.

If you're using RATA for an important recording session or a production environment, I recommend testing your configuration beforehand.

Feedback, bug reports, suggestions, and weird ideas are always welcome.

[Open an issue](https://github.com/alvin-wrn/rata/issues)

## License

RATA is released under the [MIT License](LICENSE).

Feel free to explore, modify, and experiment with the source code.

## Free for everyone

Like my other projects, RATA is completely free.

I'm building it because I enjoy experimenting with programming, music, and technology. Since I'm already doing it for myself, I might as well share it with others.

If you find something useful here and would like to support my work, you can find me on Patreon.

Your support is always appreciated, never expected. ♡

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-EAB308?style=for-the-badge&logo=patreon&logoColor=black)](https://www.patreon.com/c/alvin_wrn)

---

*Welcome to the rat's laboratory.* 🐀
