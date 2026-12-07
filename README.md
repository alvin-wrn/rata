# Random Audiovisual Tools & Analyzers (RATA) 🐀

> [!WARNING]
> **Windows Defender may flag RATA as a virus. It's a false positive.**
>
> The detection (`Trojan:Win32/Phonzy.A!ml` or similar) comes from a machine learning model guessing what the file looks like. RATA is unsigned, changes constantly, captures screen and audio, and can stream over the network, so I sort of get the confusion. The source code is all here if you'd rather read it or build it yourself.
>
> **RATA is not going to be signed.** Signing means paperwork, I get overwhelmed by paperwork very quickly, and I'm not charging for this software anyway.
>
> **The plan is an installer.** Once development settles down and things stop changing so fast, it will let you choose the installation folder and add RATA's executable to Defender's exclusions for you. It will need administrator permissions.
>
> **Until then, if you trust RATA, you can exclude it yourself:**
>
> 1. Create a folder for RATA.
> 2. Open **Windows Security → Virus & threat protection → Manage settings → Add or remove exclusions** and add that folder.
> 3. Download the ZIP into that folder and extract it there.
>
> Defender won't scan anything inside an excluded folder, so keep only RATA in it.

![Status](https://img.shields.io/badge/Status-Perpetually%20Experimental-EAB308?style=flat-square)
![Platform](https://img.shields.io/badge/Platform-Windows-555555?style=flat-square)
![Language](https://img.shields.io/badge/Language-C99-00599C?style=flat-square)
![License](https://img.shields.io/badge/License-MIT-EAB308?style=flat-square)
![Roadmap](https://img.shields.io/badge/Roadmap-What%20Roadmap%3F-555555?style=flat-square)

*Somewhere between curiosity and questionable engineering decisions.*

## What is RATA?

RATA is my personal playground for audio, video, digital signal processing, audiovisual analysis, and whatever else I feel like experimenting with.

Originally born from ideas explored in [Light Audio Driver (LAD)](https://github.com/alvin-wrn/lad), RATA has evolved into a modular audiovisual environment where sources, processors, analyzers, compositions, encoders, and destinations coexist within a single visual workspace.

It's both a functional production tool and a place for me to explore ideas without worrying too much about what a conventional audio or video application is supposed to be.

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

- Sources generate signals.
- Processors transform them.
- Analyzers examine them.
- Layouts compose them.
- Variants encapsulate alternative configurations.
- Encoders prepare them.
- Destinations receive them.

The user decides how everything is connected.

A simple setup might consist of nothing more than an audio input connected to a pair of headphones.

A more elaborate setup might involve multiple audio sources, parallel processing chains, camera capture, video composition, analytical instruments, independent monitoring, simultaneous recording, and live streaming.

Both belong on the same canvas.

![One-Person Live Concert: camera, visuals, voice, guitar, and backing track routed to a stream and a recording](assets/one-person-live-concert.webp)

*The "One-Person Live Concert" preset: a camera over visuals, a voice, a guitar with switchable channels, and a backing track, all streamed and recorded from the same map. On the right, the inspector of the voice compressor.*

## Audio

RATA builds upon the audio engine and custom DSP experiments originally developed for LAD.

The audio side of the project currently explores:

- Native ASIO and WASAPI integration.
- Flexible audio routing, mixing, and distribution.
- Physical devices, application audio, and system loopbacks.
- Custom ASIO buses.
- Independent channel routing and connection muting.
- Real-time polyphonic pitch shifting.
- A second, experimental pitch shifter with voice (formant) preservation.
- Automatic pitch correction.
- MIDI-driven pitch transformations.
- Musical control through MIDI devices, MIDI files, and computer keyboards.
- Modulation, equalization, and dynamics processing.
- Instrument processing and sound design.
- Parallel processing and independent Dry/Wet controls.
- Sidechain inputs, so one signal can control another.
- Automatic delay compensation between parallel paths.

Rather than imposing a predefined effects chain, RATA allows audio processors to be connected according to the user's needs.

The same source can be sent to multiple processing paths, monitored independently, analyzed, mixed with other signals, or prepared for recording.

## Master FX and sound design

Rather than focusing exclusively on recreating specific commercial equipment, I enjoy exploring the underlying principles that give effects and audio processors their character.

The idea behind RATA's more advanced processors is to expose the parameters that would otherwise remain hidden behind a particular model or preset.

This includes experiments with:

- Overdrive, distortion, and fuzz.
- Configurable nonlinear transfer curves.
- Clipping, asymmetry, harmonics, and saturation.
- Oversampling and antialiasing techniques.
- Frequency-dependent processing.
- Dynamics, modulation, and transient shaping.
- Delay and reverberation.
- Virtual microphone characteristics and placement.
- Acoustic and electronic response shaping.

Instead of providing a collection of fixed devices, RATA attempts to provide flexible tools with which different behaviors can be constructed.

Presets can serve as starting points rather than restrictions.

Sometimes the goal is to reproduce a familiar sound.

Sometimes the goal is to create something that probably shouldn't exist.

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
- Color, saturation, and luminosity adjustments.
- Real-time composition previews.
- GPU-assisted video processing.
- Audio and video encoding.
- Integrated audiovisual recording and export.
- Live streaming through RTMP and RTMPS.
- Virtual camera integration.

Video follows the same general philosophy as audio: sources and processors can be connected visually instead of being restricted to a predefined workflow.

## Audio and video analyzers

Being able to transform a signal is useful.

Being able to understand what you're transforming is even better.

RATA includes dedicated analytical instruments that can be connected to different points in the graph without intentionally altering the signal being examined.

### Audio analysis

| Analyzer | Purpose |
|---|---|
| Tuner | Pitch estimation and tuning. |
| Waveform | Time-domain signal visualization. |
| Spectrum | Frequency distribution and spectral analysis. |
| Stereo | Stereo imaging, phase correlation, and balance. |
| Loudness | LUFS, peak levels, True Peak, LRA, and PLR measurements. |
| Tonality | Musical note, scale, and tonal structure estimation, including experimental microtonal analysis. |
| Diagnosis | Detection of common sound problems, with a proposed processing chain to repair them. |
| Match | Comparison of two sounds, with a proposed processing chain to bring one closer to the other. |

![Diagnosis analyzer listening to the system audio, with one problem found](assets/diagnosis.webp)

*Diagnosis listening to the computer's audio next to the "Analyze What's Playing" preset. It found noise in the pauses and offers to look for a repair.*

### Video analysis

| Analyzer | Purpose |
|---|---|
| Histogram | Tonal distribution, channel levels, and clipping indicators. |
| Waveform | Spatial luminance and RGB level analysis. |
| Vectorscope | Chromatic distribution, saturation, and color reference guides. |
| Palette | Dominant colors, color harmony, colorfulness, and chromatic relationships. |
| Attention | Computational visual saliency, estimated focal points, and composition analysis. |

These tools can be used to examine individual sources, evaluate processing results, compare configurations, or inspect an entire audiovisual composition.

Some analyzers focus on measurable physical properties.

Others explore more interpretive concepts such as musical tonality, color harmony, and visual attention.

The latter are intended to complement human judgment rather than replace it. Their results are estimates based on computational models, not universal assessments of artistic quality or human perception.

## Variants

Complex configurations don't necessarily need to occupy a complex workspace.

Variants allow groups of connected nodes to be encapsulated within a single node, with multiple interchangeable positions containing their own internal configurations.

This makes it possible to prepare different processing structures without constantly rebuilding the surrounding graph.

A Variant might represent:

- Different guitar tones.
- Alternative voice processing chains.
- Different audiovisual scenes.
- Color grading alternatives.
- Independent effects configurations.
- Experimental processing variations.

Positions can be selected directly or assigned keyboard shortcuts.

The surrounding graph remains connected while its internal configuration changes.

## Presets, notes, and workspace editing

RATA provides several tools to make larger configurations easier to manage:

- Reusable presets containing groups of nodes and their connections.
- Undo and Redo.
- Node insertion and replacement.
- Node alignment tools.
- Searchable node library.
- Map annotations.
- Node-specific annotations.
- Parameter-specific annotations.
- Customizable workspace appearance.

The idea is to make experimentation reversible, configurations reusable, and complex workspaces easier to understand.

A shared preset can contain not only a processing chain, but also explanations of why it was built that way.

## Recording, export, and streaming

Recording and streaming are treated as destinations within the graph rather than isolated features.

Audio and video can be captured, processed, analyzed, monitored, composed, and prepared through independent nodes.

RATA explores different production workflows, including:

- Combined audiovisual recording.
- Independent audio and video exports.
- Multiple recording sources.
- Simultaneous combined and separate exports.
- Live audiovisual streaming.
- Independent local monitoring.

For example, a musical performance could be recorded together with its processed audio, while independent signals are preserved for further production.

The same workspace could also be used to prepare a live stream or provide a virtual camera feed.

The idea is to make distribution a natural extension of the existing workspace rather than requiring an entirely separate audiovisual configuration.

## Native by design

RATA follows the same general development philosophy as LAD:

- Written in C99.
- Native Windows APIs.
- Direct control over audio and video processing.
- ASIO and WASAPI for audio integration.
- Direct3D 11 and Media Foundation for multimedia processing.
- No third-party application frameworks or runtime dependencies.
- Custom DSP and analytical algorithms.
- Performance-conscious implementation.
- Resource usage that scales with the work being performed.

I enjoy understanding what happens underneath the abstractions and building things from the ground up whenever it makes sense.

I also like the idea that an application can offer a considerable amount of functionality without requiring a considerable amount of storage or memory.

A feature that isn't being used shouldn't necessarily occupy resources, and complexity that isn't needed shouldn't necessarily be visible.

Sometimes that means finding a simpler solution.

Sometimes that means spending several hours implementing something that probably already exists somewhere.

Either way, I usually learn something interesting.

## What can you do with RATA?

Whatever the available nodes allow you to build.

Some possible use cases include:

- Instrument processing and monitoring.
- Guitar sound design.
- Custom system-wide audio configurations.
- Audio routing between applications.
- Musical and DSP experimentation.
- Real-time voice transformations.
- Pitch, tonal, and spectral analysis.
- Loudness and stereo monitoring.
- Recording musical performances.
- Podcast production.
- Screen and camera recording.
- Live streaming.
- Audiovisual composition.
- Color correction and analysis.
- Visual composition studies.
- Independent audio and video capture.
- Preparing media for further production.
- Making perfectly normal songs sound completely ridiculous.

This is not intended to be a definitive feature list.

By the time you read this, there might already be something else in there.

## Download

Precompiled binaries, when available, can be found in the repository's [bin directory](https://github.com/alvin-wrn/rata/tree/main/bin).

You can also download the entire repository:

[Download RATA as ZIP](https://github.com/alvin-wrn/rata/archive/refs/heads/main.zip)

Keep the distributed files together, as some functionality requires the accompanying ASIO driver and virtual camera binaries.

## Building from source

RATA is developed for Windows using C99 and native system APIs.

Clone the repository:

    git clone https://github.com/alvin-wrn/rata.git
    cd rata

Run the included Windows build script:

    build.bat

Refer to the build script for the current compiler requirements, paths, and generated binaries.

As RATA is an experimental project, its build process and internal architecture may evolve over time.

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

Analytical instruments and computational models should not be assumed to be certified measurement tools.

Things may work beautifully, behave unexpectedly, or break in spectacularly creative ways.

If you're using RATA for an important recording session, live stream, or production environment, I recommend testing your configuration beforehand.

Feedback, bug reports, suggestions, and weird ideas are always welcome.

[Open an issue](https://github.com/alvin-wrn/rata/issues)

## License

RATA is released under the [MIT License](LICENSE).

Feel free to explore, modify, and experiment with the source code.

## Free for everyone

Like my other projects, RATA is completely free.

There are no paid editions, subscriptions, premium processors, or features hidden behind a paywall.

I'm building it because I enjoy experimenting with programming, music, audiovisual production, and technology.

Since I'm already doing it for myself, I might as well share it with others.

If you find something useful here and would like to support my work, you can find me on Patreon.

Your support is always appreciated, never expected. ♡

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-EAB308?style=for-the-badge&logo=patreon&logoColor=black)](https://www.patreon.com/c/alvin_wrn)

## What comes next?

Whatever happens to catch my attention.

RATA was originally named Random Audio Tools & ASIO. Over time, audio routing turned into signal processing, signal processing led to audiovisual production, and audiovisual production eventually led to analytical instruments exploring everything from frequency spectra to musical scales, color harmony, and visual attention.

The name changed to Random Audiovisual Tools & Analyzers.

The philosophy didn't.

RATA doesn't have a fixed roadmap, a permanent feature list, or a particular destination it needs to reach.

Some experiments may become permanent additions.

Others might be rewritten, removed, or eventually become independent projects.

Not every idea needs to become a product, and not every experiment needs to have a practical purpose.

That's what RATA is for.

---

*Welcome to the rat's laboratory.* 🐀
