# Random Audio Tools & ASIO (RATA) 🐀

![Status](https://img.shields.io/badge/Status-Perpetually%20Experimental-EAB308?style=flat-square)
![Platform](https://img.shields.io/badge/Platform-Windows-555555?style=flat-square)
![Language](https://img.shields.io/badge/Language-C99-00599C?style=flat-square)
![License](https://img.shields.io/badge/License-MIT-EAB308?style=flat-square)
![Roadmap](https://img.shields.io/badge/Roadmap-What%20Roadmap%3F-555555?style=flat-square)

*Somewhere between curiosity and questionable engineering decisions.*

## What is RATA?

RATA is my personal playground for audio, video, digital signal processing, and whatever else I feel like experimenting with.

Originally born from ideas explored in [Light Audio Driver (LAD)](https://github.com/alvin-wrn/lad), RATA has gradually evolved into a modular audiovisual environment where sources, processors, compositions, encoders, and destinations coexist within a single visual workspace.

It's both a functional tool and a place for me to explore ideas without worrying too much about what a conventional audio or video application is supposed to be.

There is no fixed destination for this project.

## It actually started with the interface

Interestingly enough, my main motivation for creating RATA wasn't an audio-related limitation.

I simply wanted a workspace that I genuinely enjoyed looking at and using.

I wanted to be able to hide every unnecessary panel, leaving nothing but the routing map, its nodes, and their connections.

There's something surprisingly peaceful about having a complex system running behind such a simple interface.

That's why RATA puts the canvas at the center of the experience.

The library and configuration inspector can be hidden whenever they aren't needed. The background, its opacity, the grid, and the overall theme can be customized to make the workspace feel more personal.

There is even a light theme, for those brave enough to use one.

![RATA Workspace](assets/Captura%20de%20pantalla%202026-12-05%20073830.png)

## Everything is connected

Rather than organizing functionality around predefined workflows, RATA treats audio and video as signals flowing through a graph.

Sources generate signals.
Processors transform them.
Layouts compose them.
Encoders prepare them.
Destinations receive them.

The user decides how everything is connected.

Audio devices, applications, ASIO buses, screens, cameras, effects, and recording tools can coexist within the same workspace.

A simple setup might consist of nothing more than an audio input connected to a pair of headphones.

A more elaborate setup might involve multiple audio sources, independent processing chains, video composition, monitoring, and simultaneous exports.

Both belong on the same canvas.

## Audio

RATA builds upon the audio engine and custom DSP experiments originally developed for LAD.

The audio side of the project currently explores:

- Native ASIO and WASAPI integration.
- Flexible audio routing, mixing, and distribution.
- Physical devices, application audio, and system loopbacks.
- Custom audio buses.
- Independent audio processing nodes.
- Real-time polyphonic pitch shifting.
- A second, experimental pitch shifter with voice (formant) preservation.
- Automatic pitch correction.
- MIDI-driven pitch transformations.
- Musical control through MIDI devices and computer keyboards.
- Modulation, spectral, and dynamic processing.
- Parallel processing and independent Dry/Wet controls.
- Sidechain inputs, so one signal can control another, and automatic delay compensation between paths.
- A diagnosis that listens, says what is wrong with a sound, and proposes a chain that repairs it.
- A sound matcher that compares two signals and looks for the processors that bring one closer to the other.

Rather than imposing a predefined effects chain, RATA allows audio processors to be connected according to the user's needs.

The same source can be sent to multiple processing paths, monitored independently, mixed with other signals, or prepared for recording.

## Video

The video side of RATA started with a surprisingly simple problem.

I wanted to record my screen together with audio that was being processed inside RATA.

Since conventional recording software couldn't directly access that processed signal through the interfaces I was using, I decided to experiment with video capture myself.

Things got slightly out of hand.

RATA now explores:

- Desktop and window capture.
- Camera capture.
- Images, colors, and text as sources.
- Independent video processing nodes.
- Multi-source visual composition.
- Custom layouts and aspect ratios.
- Layer positioning, scaling, and cropping.
- Color and luminosity adjustments.
- Real-time composition previews.
- GPU-assisted video processing.
- Audio and video encoding.
- Integrated audiovisual recording and export.

Video follows the same general philosophy as audio: sources and processors can be connected visually instead of being restricted to a predefined workflow.

## Recording and export

Recording is treated as another destination within the graph rather than an isolated feature.

Audio and video can be captured, processed, monitored, composed, and prepared for export through independent nodes.

RATA explores different recording workflows, including:

- Combined audiovisual recording.
- Independent audio and video exports.
- Multiple recording sources.
- Simultaneous combined and separate exports.

For example, a musical performance could be recorded together with its processed audio, while independent audio signals are preserved for further production.

The idea is to make recording a natural extension of the existing workspace rather than requiring an entirely separate audio configuration.

## The DSP side of things

I particularly enjoy experimenting with alternative approaches to signal processing problems, especially when there is an opportunity to improve responsiveness, efficiency, or the natural character of the resulting audio.

RATA provides a space to explore pitch and frequency estimation, musical transformations, modulation, equalization, dynamics processing, signal analysis, and other techniques.

Some of these experiments are intended to solve actual production problems.

Others exist because I wanted to find out what would happen.

Sometimes that means developing a low-latency pitch-shifting algorithm.

Sometimes it means making someone on YouTube sing a MIDI file in real time.

Both are equally valid reasons to experiment.

## Native by design

RATA follows the same general development philosophy as LAD:

- Written in C99.
- Native Windows APIs.
- Direct control over audio and video processing.
- ASIO and WASAPI for audio integration.
- Direct3D and Media Foundation for multimedia processing.
- Minimal reliance on external frameworks.
- Performance-conscious implementation.

I enjoy understanding what happens underneath the abstractions and building things from the ground up whenever it makes sense.

Sometimes that means finding a simpler solution.

Sometimes that means spending several hours implementing something that probably already exists somewhere.

Either way, I usually learn something interesting.

## What can you do with RATA?

Whatever the available nodes allow you to build.

Some possible use cases include:

- Instrument processing and monitoring.
- Custom system-wide audio configurations.
- Audio routing between applications.
- Musical and DSP experimentation.
- Real-time voice transformations.
- Recording musical performances.
- Screen and camera recording.
- Audiovisual composition.
- Independent audio and video capture.
- Preparing media for further production.
- Making perfectly normal songs sound completely ridiculous.

This is not intended to be a definitive feature list.

By the time you read this, there might already be something else in there.

## Download

Precompiled binaries, when available, can be found in the repository's [bin directory](https://github.com/alvin-wrn/rata/tree/main/bin).

You can also download the entire repository:

[Download RATA as ZIP](https://github.com/alvin-wrn/rata/archive/refs/heads/main.zip)

Keep the distributed files together, as the application may require its accompanying ASIO driver binaries and takes its starting presets from the `Presets` folder.

## Building from source

RATA is developed for Windows using C99 and native system APIs.

Clone the repository:

    git clone https://github.com/alvin-wrn/rata.git
    cd rata

Run the included Windows build script:

    build.bat

Refer to the build script for the current compiler requirements, paths, and generated binaries.

As RATA is an experimental project, its build process and internal architecture may evolve over time.

## What comes next?

Whatever happens to catch my attention.

RATA doesn't have a fixed roadmap, a permanent feature list, or a particular destination it needs to reach.

Some experiments may become permanent additions.
Others might be rewritten, removed, or eventually become independent projects.

Not every idea needs to become a product, and not every experiment needs to have a practical purpose.

That's what RATA is for.

## Related projects

### Light Audio Driver (LAD)

A lightweight ASIO driver with visual audio routing and an integrated custom real-time pitch-shifting engine.

https://github.com/alvin-wrn/lad

### LAD Pitch

The original LAD pitch-shifting engine adapted into an independent VST3 plugin.

https://github.com/alvin-wrn/lad_pitch

## A small disclaimer

RATA is an actively evolving experimental project.

Some features may be incomplete, unstable, or subject to significant changes.

Things may work beautifully, behave unexpectedly, or break in spectacularly creative ways.

If you're using RATA for an important recording session or a production environment, I recommend testing your configuration beforehand.

Feedback, bug reports, suggestions, and weird ideas are always welcome.

[Open an issue](https://github.com/alvin-wrn/rata/issues)

## License

RATA is released under the [MIT License](LICENSE).

Feel free to explore, modify, and experiment with the source code.

## Free for everyone

Like my other projects, RATA is completely free.

I'm building it because I enjoy experimenting with programming, music, audiovisual production, and technology.

Since I'm already doing it for myself, I might as well share it with others.

If you find something useful here and would like to support my work, you can find me on Patreon.

Your support is always appreciated, never expected. ♡

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-EAB308?style=for-the-badge&logo=patreon&logoColor=black)](https://www.patreon.com/c/alvin_wrn)

---

*Welcome to the rat's laboratory.* 🐀
