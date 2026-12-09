# Random Audiovisual Tools & Analyzers (RATA) 🐀

![Status](https://img.shields.io/badge/Status-Perpetually%20Experimental-EAB308?style=flat-square)
![Platform](https://img.shields.io/badge/Platform-Windows-555555?style=flat-square)
![Language](https://img.shields.io/badge/Language-C99-00599C?style=flat-square)
![License](https://img.shields.io/badge/License-MIT-EAB308?style=flat-square)
![Roadmap](https://img.shields.io/badge/Roadmap-What%20Roadmap%3F-555555?style=flat-square)

*Somewhere between curiosity and questionable engineering decisions.*

> [!WARNING]
> **Windows Defender may flag RATA's unsigned binaries.**
>
> RATA has received detections such as `Trojan:Win32/Phonzy.A!ml`. I suspect these are false positives, but this has not been independently confirmed.
>
> RATA is unsigned, changes constantly, captures screen and audio, registers multimedia components, and can stream over the network.
>
> I currently have no plans to purchase a commercial signing certificate. This is a free, independently developed project, and I would rather spend my time developing it than dealing with paperwork.
>
> The complete source code is available in this repository. If you are uncomfortable running the distributed binaries, you can inspect the source, build RATA yourself, or wait until the detection has been independently reviewed.
>
> **If you trust RATA, you can exclude it from Windows Defender:**
>
> 1. Create a folder for RATA.
> 2. Open **Windows Security → Virus & threat protection → Manage settings → Add or remove exclusions** and add that folder.
> 3. Download the ZIP into that folder and extract it there.
>
> Defender won't scan anything inside an excluded folder, so keep only RATA in it.

> [!NOTE]
> **About the future of RATA.**
>
> Somewhere along the way, my ambitions for RATA outgrew it. What I want to build now reaches into territory where RATA's minimal, friendly interface, and many of the design decisions behind it, start to get in the way.
>
> Rather than bend RATA into something it was never meant to be, I've started a parallel project called [**Greedy**](https://github.com/alvin-wrn/greedy), designed from the ground up for that larger scope.
>
> RATA isn't going anywhere, but its updates will be less frequent from now on.

## What is RATA?

RATA is my personal playground for audio, video, digital signal processing, audiovisual production, analysis, and whatever else I feel like experimenting with.

Originally born from ideas explored in [Light Audio Driver (LAD)](https://github.com/alvin-wrn/lad), RATA has evolved into a modular audiovisual environment where sources, processors, analyzers, compositions, encoders, and destinations coexist within a single visual workspace.

It's both a functional production tool and a place for me to explore ideas without worrying too much about what a conventional audio or video application is supposed to be.

The idea is simple:

Connect what you need, configure it however you want, and ignore everything else.

There is no fixed destination for this project.

## Contents

- [The workspace](#it-actually-started-with-the-interface)
- [Getting started](#getting-started)
- [Audio](#audio)
- [Master FX and sound design](#master-fx-and-sound-design)
- [Video](#video)
- [Audio and video analyzers](#audio-and-video-analyzers)
- [Diagnosis and Match](#diagnosis-and-match)
- [Variants](#variants)
- [Shared workspaces](#shared-workspaces)
- [Presets and annotations](#presets-notes-and-workspace-editing)
- [Recording and streaming](#recording-export-and-streaming)
- [High-resolution screenshots](#high-resolution-screenshots)
- [Performance and native implementation](#native-by-design)
- [Download](#download)
- [Building from source](#building-from-source)
- [Related projects](#related-projects)
- [Support and future development](#free-for-everyone)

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

| Node type | Purpose |
|---|---|
| Sources | Introduce audio, video, or other audiovisual content into the graph. |
| Processors | Transform signals. |
| Analyzers | Examine signals and their characteristics. |
| Mixers | Combine and distribute signals. |
| Layouts | Compose visual content. |
| Variants | Encapsulate interchangeable processing configurations. |
| Encoders | Prepare audio and video for distribution. |
| Destinations | Receive signals for monitoring, recording, streaming, or other output. |

The user decides how everything is connected.

Audio and video can follow independent paths, interact where necessary, and coexist within the same workspace.

A simple setup might consist of nothing more than an audio input connected to a pair of headphones.

A more elaborate setup might involve multiple audio sources, parallel processing chains, camera capture, video composition, analytical instruments, independent monitoring, simultaneous recording, and live streaming.

Both belong on the same canvas.

![One-Person Live Concert: camera, visuals, voice, guitar, and backing track routed to a stream and a recording](assets/one-person-live-concert.webp)

*The "One-Person Live Concert" preset: a camera over visuals, a voice, a guitar with switchable channels, and a backing track, all streamed and recorded from the same map. On the right, the inspector of the voice compressor.*

## Getting started

You don't need to understand every processor, analyzer, or configuration parameter before using RATA.

There are two general ways to begin:

- Build a configuration from scratch using the node library.
- Load a factory preset and modify it according to your needs.

The included presets cover simple audio monitoring, instrument processing, voice processing, recording, streaming, and more elaborate audiovisual productions.

### Some simple configurations

| I want to... | A possible starting configuration |
|---|---|
| Hear my microphone | Audio Input → Audio Output |
| Process my guitar | Audio Input → Audio Processors → Audio Output |
| Analyze a sound | Audio Source → Audio Analyzer |
| Record computer audio | System Loopback → Audio Encoder → Recording |
| Inspect my camera | Camera → Video Analyzer |
| Improve a camera image | Camera → Video Processors |
| Record a performance | Audio and Video Sources → Processing → Encoding → Recording |
| Prepare a live production | Audio and Video Sources → Processing and Composition → Encoding → Streaming |

These are conceptual examples, not mandatory processing structures.

Nodes can be added, removed, rearranged, or connected differently whenever necessary.

Start with whatever you actually need.

The rest can wait.

### Keys that mute

Every audio or video input can have a mute key: a keyboard key, a mouse button, or a button of a MIDI device or a game controller, set in its inspector. It works while another program is in front.

By default each press flips the mute. With *While held*, it changes only while the key is down: a producer's microphone that stays closed and opens only while they are talking, for example.

The key is not taken away from the other program. A plain letter also flips the mute when you type it somewhere else, so a key you don't write with is a better choice.

## Audio

RATA builds upon the audio engine and custom DSP experiments originally developed for LAD.

### Audio integration and routing

- Native ASIO and WASAPI integration.
- Shared and exclusive WASAPI operation.
- Physical audio devices.
- Application audio capture.
- System audio loopback.
- Audio files as sources.
- Custom ASIO buses.
- Independent channel routing.
- Flexible audio mixing and distribution.
- Independent connection muting.
- Parallel processing.
- Sidechain inputs.
- Automatic delay compensation between parallel paths.
- Independent Dry/Wet controls.

Signals can be distributed across multiple processing paths, monitored independently, mixed with other signals, analyzed at different stages, or prepared for recording and streaming.

RATA's ASIO driver allows compatible applications to exchange audio with the routing environment.

### Devices as they are

Windows and the drivers often change the sound on their own: loudness, equalizers, noise suppression. RATA opens inputs and outputs in raw mode, so in shared mode the sound arrives and leaves without those effects and the other programs keep playing. The inspector says when a device does not allow it.

- What a device needs waiting in its buffer is measured while it runs instead of being a fixed margin. It comes down when the device is regular and goes up when it is not.
- The sound of an app is captured after the effects its own output device has on. To capture it untouched, use *Turn off Windows enhancements while RATA is open* in the inspector of the App or Loopback node (inputs and outputs have it too when Windows does not let them skip those effects). It is off by default. It applies to the whole device, and programs playing on it reopen their sound at that moment. When RATA closes, the device goes back to how it was. If RATA could not close normally, that happens the next time it starts.

On the laptop it is developed on, the copy of an app sent back to the same headphones in shared mode went from 80 to 60 ms after the original, with blocks of 64 samples. Most of what is left is Windows capturing the app and mixing it.

### ASIO buses

Every bus is an ASIO driver of its own, created from the map and registered in Windows with one click.

- 1 to 128 channels to the program and 1 to 128 from it, each number on its own. The node grows with its channels.
- Up to 16 programs at once on one bus: they all hear what RATA sends, and what they play is mixed. A bus can also be kept for one program at a time.
- 32-bit, 32-bit float, or 24-bit samples.
- Any buffer from 32 to 2048 samples in each program, or a fixed one.
- Each program at its own sample rate, converted by RATA, or only RATA's rate with nothing converted.
- Channel names can be plain numbers or what is wired to each channel on the map, so the program shows "Vocals L" instead of "In 3".
- A meter for each channel, and the list of programs on the bus with their rate, buffer, and dropouts.
- Changes apply while programs are open: they are asked to open the driver again, as with a hardware interface.
- The channels of a registered bus are remembered, so a program can be opened before RATA. The sound starts when RATA does.
- The control panel button of the program opens the bus in RATA.

Holding Shift while a wire is dropped connects the rest of the channels in order, also from the other selected nodes. With Ctrl+Shift, each selected node gives only that channel.

### Pitch processing

Pitch shifting remains an important part of RATA's identity.

It started because I wanted to play my guitar as if it were a bass without sacrificing the feeling of playing an instrument in real time.

**Pitch** is a custom polyphonic, spectral pitch shifter:

- Both channels share the same analysis and the same phases, so the stereo image stays as it was in the original signal.
- Formants can stay in place or move on their own.
- **Output Delay** is any time from 0.67 to 21 ms (5.3 by default). A shorter delay responds faster; a longer one is cleaner, above all with low notes and sustained chords, and costs less CPU.
- The dry signal of its Mix control waits as long as the shifted one, so both are heard together.

### Vibrato

**Vibrato** reads the sound faster and slower, with the same reading head as Auto-Tune, so all frequencies arrive together.

- **Output Delay** is any time from 0.5 to 40 ms (3 by default). When it is enough for the whole swing, the waveform is only read faster and slower. With less, whole periods are repeated or skipped to fit. One semitone each way five times a second needs 2.3 ms; slower or wider swings need more.
- The dry signal of its Dry/Wet control waits as long as the moved one.

### Auto-Tune

**Auto-Tune** puts what is sung or played on the notes it is given. It does not rebuild the sound from its frequencies. It plays the original waveform slightly faster or slower and joins it at whole periods, so the result stays close to the original instead of sounding like a vocoder.

- **Tune**, **Steady**, and **Speed** are separate: how far the note is corrected, how much vibrato and drift is removed, and how quickly the correction arrives. Low Speed gives the hard, stepped effect.
- **Note Hold** keeps a note from flickering between two neighbors.
- **Keep Formants** and **Formant Shift** control the character of the voice separately from its note.
- **Listen For** chooses between a single voice and full chords, or decides on its own. The notes of a chord move together.
- **Output Delay** is any time from 0.5 to 40 ms (6 by default). At 1 ms, low voices average a few milliseconds more, because their periods are longer than the delay.
- The inspector shows the note it hears and the note it plays.

### Vocoder

**Vocoder** makes an instrument speak with the voice that enters it.

- The instrument can be one of its own (Saw, Square, Strings, or Noise) or any signal connected to its Sidechain input.
- 8 to 48 bands.
- Consonants are made apart, so words stay understandable.
- Background noise can be removed before it reaches the instrument.
- Harmony, Glide, Formant Shift, Attack, and Release.
- **Output Delay** is how long the instrument may take to follow the voice: any time from 2.5 to 8.5 ms (4 by default), as it averages on speech. The voice of its Mix control waits as long, so both say the same at once.

### Where their notes come from

Auto-Tune and Vocoder share the same sources of notes:

| Source | Notes |
|---|---|
| All | The nearest of the twelve notes, or of the ones you leave on. |
| Scale | A key and a scale. |
| MIDI File | The notes of a file, which starts when you start singing. |
| MIDI Input | The notes held on a MIDI device. |
| Keyboard | The notes held on the computer keyboard. |

### Musical transformations

RATA also explores:

- Automatic pitch correction.
- Musical scale-based pitch transformations.
- MIDI-driven pitch control.
- MIDI device input.
- MIDI file-based musical control.
- Computer keyboard-based musical control.
- Pitch modulation and vibrato.
- Experimental vocal and instrumental transformations.

Sometimes these tools are useful for music production.

Sometimes they are useful for making people sing melodies they never intended to sing.

Both are perfectly acceptable.

### Noise reduction

RATA includes a configurable noise reduction processor that uses spectral analysis to guide frequency-dependent attenuation.

The implementation explores:

- Automatic noise profile tracking.
- Noise profile learning.
- Learned noise profiles.
- Frequency-dependent noise attenuation.
- Transient preservation.
- Power-line hum and harmonic reduction.
- Optional lookahead.

Rather than relying exclusively on spectral reconstruction, the processor uses the analysis to control filters operating on the audio signal.

The intention is to provide useful noise reduction while retaining control over processing latency and behavior.

### Output delay

Some processors sound better when they can wait for what comes next. How long they wait is always a setting, and the choice between quality and time is yours.

| Processor | Setting | Default |
|---|---|---|
| Pitch, Auto-Tune, Vocoder, Vibrato | Output Delay | 5.3, 6, 4, and 3 ms |
| Compressor, Limiter, Gate, Transient Shaper, Noise Reduction | Lookahead (Output Delay) | 0 ms |
| Limiter, peaks between samples | True Peak, 0.25 ms more at 48 kHz | Off |
| Overdrive, Distortion, Fuzz, Mic Placement | Oversampling, 0 to 0.13 ms at 48 kHz | The one in each |

Every other processor works without delay. RATA knows the delay of each one, and parallel paths of the same sound wait for each other.

In the Limiter, lookahead brings the level down before a peak instead of at the peak. With peaks 6 dB over the ceiling and a 200 Hz tone, distortion measured -42 dB without it, -67 dB with 1.5 ms, and none with 3 ms. No sample goes over the ceiling in any case.

## Master FX and sound design

Rather than focusing exclusively on recreating specific commercial equipment, I enjoy exploring the underlying principles that give effects and audio processors their character.

The idea behind RATA's more advanced processors is to expose parameters that would otherwise remain hidden behind a particular model or preset.

Instead of providing a collection of fixed devices, RATA attempts to provide flexible tools with which different behaviors can be constructed.

### Nonlinear processing

The Drive processors (Overdrive, Distortion, and Fuzz) explore different approaches to:

- Overdrive, distortion, and fuzz.
- Configurable nonlinear transfer functions.
- Symmetrical and asymmetrical clipping.
- Harmonic generation.
- Bias and operating-point adjustments.
- Saturation.
- Oversampling and antialiasing.
- Frequency-dependent distortion.
- Multistage nonlinear processing.
- Custom transfer curves.
- Dynamic nonlinear behavior.
- Tone shaping.

The intention is not to claim an exact recreation of every existing piece of analog equipment.

It is to provide enough control over the underlying behavior to construct different types of distortion within a common processing environment.

### Virtual microphone characteristics

The Mic Placement processor explores how different microphone and placement characteristics can affect the resulting sound.

This includes configurable aspects of:

- Polar response.
- Diaphragm characteristics.
- Speaker dimensions.
- Relative microphone positioning.
- Distance and angle.
- Frequency response.
- Presence and air.
- Acoustic coloration.
- Electronic response.
- Noise and saturation.
- Propagation delay.

These are configurable models rather than measurements of specific physical microphones or recording environments.

### Additional processing

Other audio processing experiments include:

- Equalization and filtering.
- Dynamics processing.
- Compression and limiting.
- Gating and expansion.
- Modulation.
- Transient shaping.
- Delay and reverberation.
- Stereo processing.
- Instrument and voice processing.

Presets can serve as starting points rather than restrictions.

Sometimes the goal is to reproduce a familiar sound.

Sometimes the goal is to create something that probably shouldn't exist.

## Video

The video side of RATA started with a surprisingly simple problem.

I wanted to record my screen together with audio that was being processed inside RATA.

Since conventional recording software couldn't directly access that processed signal through the interfaces I was using, I decided to experiment with video capture myself.

Things got slightly out of hand.

### Video sources

- Desktop capture.
- Individual window capture.
- Camera capture.
- Video files.
- Images, HDR ones included (EXR and HDR PNG).
- Solid colors.
- Text.

### Video processing and composition

- Independent video processing nodes.
- Multi-source visual composition.
- Custom layouts and aspect ratios.
- Layer positioning, scaling, and cropping.
- Color and luminosity adjustments.
- Saturation and color correction.
- Creative visual processing.
- Real-time composition previews.
- GPU-assisted video processing.
- HDR from the source to the recording.

Video follows the same general philosophy as audio: sources and processors can be connected visually instead of being restricted to a predefined workflow.

A camera can be processed, analyzed, combined with another visual source, independently recorded, or sent to a composition.

Different processing configurations can coexist without necessarily affecting one another.

### HDR

An HDR screen, an HDR image, or a 10-bit video keeps its highlights through Layouts and Video Processors, and leaves as HDR10 (PQ) or HLG video, or as an HDR image. Ordinary material and HDR can be mixed in one composition.

- The preview, the virtual camera, live streams, and everything recorded in 8 bits get a version adapted to ordinary screens.
- Exposure and white balance work on linear light, in HDR too: −1 EV halves the light, so 1000 nits become 500.
- Reference white and peak are 203 and 1000 nits by default (BT.2408 and BT.2100), and can be changed in Customize › HDR. White decides how bright ordinary material and the white of a composition are; peak decides where highlights stop, the HLG system gamma, and the mastering display written in HDR10 files.
- The laptop RATA is developed on has no HDR screen. The way from the file to the recording has been measured. Capturing a real HDR screen has not.

### Camera log footage

A Video Processor's Camera Log setting takes footage shot in a camera's log curve and gamut and turns it into the picture of the composition: the curve is undone to scene light, the gamut converted to BT.709 or BT.2020, and the highlights rolled off up to 16 times the white of the scene. Exposure and white balance then work on the scene light, as on the camera. In an HDR composition the highlights stay HDR.

Sony S-Log3 (S-Gamut3.Cine and S-Gamut3), ARRI LogC3 and LogC4, Panasonic V-Log, Canon Log 3, RED Log3G10, Fujifilm F-Log and F-Log2, and ACEScct. Each curve was checked against its maker's mid grey (18% gray gives 0.1800), and each gamut matrix against the published one.

## Audio and video analyzers

Being able to transform a signal is useful.

Being able to understand what you're transforming is even better.

RATA includes dedicated analytical instruments that can be connected to different points in the graph without intentionally altering the signal being examined.

### The measurements live in the map

An analyzer shows everything it measures directly in its node.

The inspector keeps only its settings, so several analyzers can be read at the same time without opening or scrolling anything.

![An original sound and two pitch-shifted versions of it, each with its own Spectrum and Stereo analyzers, frozen at the same instant](assets/analyzers.webp)

*The same sound, untouched and through two different Pitch processors, frozen at the same instant.*

Audio analyzers that listen to the same source measure the same stretch of it. When one branch arrives later than another because of its processors, the others wait for it, so the comparison stays fair. This only affects what the analyzers show. The audio itself is not delayed.

The **Analyzers: Live / Frozen** button in the title bar, or the Space key, freezes every analyzer at once.

### Audio analysis

| Analyzer | Purpose |
|---|---|
| Tuner | Pitch estimation and instrument tuning. |
| Waveform | Time-domain signal visualization. |
| Spectrum | Frequency distribution, spectral analysis, spectrograms, peak tracking, and reference curves. |
| Stereo | Stereo imaging, phase correlation, balance, and frequency-dependent stereo analysis. |
| Loudness | LUFS, peak levels, True Peak, Loudness Range (LRA), and Peak-to-Loudness Ratio (PLR), and whether the programme passes a delivery standard. |
| Tonality | Musical note, scale, and tonal structure estimation, including experimental microtonal analysis. |
| Diagnosis | Identification of potential audio problems, with proposed processing solutions. |
| Match | Comparative analysis of two audio signals, with proposed processing configurations to bring their characteristics closer together. |

Normalize and the Loudness analyzer know the usual delivery standards: EBU R128 (−23 LUFS, −1 dBTP), ATSC A/85 (−24 LKFS, −2 dBTP), ARIB TR-B32, OP-59, streaming (−14 LUFS), and Apple Music and Podcasts (−16 LUFS). Choosing one sets the target, the tolerance, and the true peak ceiling; the analyzer says whether the integrated loudness and the true peak pass. Custom leaves every value to you. Loudness gated on dialogue only, as some platforms ask, is not measured.

### Video analysis

| Analyzer | Purpose |
|---|---|
| Histogram | Tonal distribution, channel levels, and clipping indicators. |
| Waveform | Spatial luminance and RGB level analysis. |
| Vectorscope | Chromatic distribution, saturation, and color reference guides. |
| Palette | Dominant colors, color harmony, colorfulness, and chromatic relationships. |
| Attention | Computational visual saliency, estimated focal points, and composition analysis. |
| Assist | Exposure, focus, framing, and camera monitoring assistance. |

### Musical tonality

Tonality explores the estimation of musical structures from incoming audio.

Rather than treating every prominent frequency as an independent musical note, its analysis attempts to distinguish fundamental frequencies from their associated harmonic components.

The resulting information is used to estimate chromatic distributions, musical notes, tonal centers, and compatible scales.

Experimental microtonal analysis extends these concepts beyond conventional twelve-tone equal temperament.

Musical interpretation is not always unambiguous, so the results should be considered estimates rather than definitive transcriptions.

### Color and visual perception

Palette explores relationships between colors within an image, including dominant colors, chromatic distribution, colorfulness, and possible harmonic relationships.

Attention explores computational models of visual saliency, attempting to estimate which regions of an image may attract visual attention based on properties such as contrast, color, spatial structure, and composition.

These are not universal measurements of artistic quality.

In particular, computational visual saliency should not be confused with actual eye tracking or a complete model of human perception.

I find these instruments interesting precisely because they exist somewhere between measurable signal properties, mathematics, perception, and artistic interpretation.

### Camera monitoring

Assist provides visual monitoring instruments commonly associated with camera operation and audiovisual production:

- Zebras.
- False color.
- Focus peaking.
- Monochrome monitoring.
- Aspect ratio masks.
- Magnified inspection.
- Exposure and clipping indicators.

These instruments are intended to assist with framing, exposure, and focus without requiring those visual indicators to become part of the recorded or transmitted image.

### Analysis as part of the graph

Analyzers can be used to examine individual sources, evaluate processing results, compare configurations, or inspect an entire audiovisual composition.

For example, an audio signal can be examined before and after processing, allowing changes to be evaluated within the same workspace.

The same principle applies to video.

Some instruments focus on measurable physical properties.

Others explore more interpretive concepts.

Their purpose is to complement human judgment, not replace it.

## Diagnosis and Match

These two analyzers represent a somewhat different approach to signal analysis.

Instead of simply presenting information about a signal, they attempt to use that information to construct possible processing solutions.

### Diagnosis

Diagnosis examines audio for potential technical problems or undesirable characteristics.

Depending on the signal and available context, its analysis can investigate aspects such as:

- Background noise.
- Clipping and saturation.
- DC offset.
- Power-line hum.
- Unusual tonal balance.
- Signal discontinuities.
- Other potentially problematic signal characteristics.

The identified conditions can be accompanied by descriptions and suggested corrective processing.

Where applicable, Diagnosis can construct a chain using RATA's existing processors.

The intention is not to hide the correction behind a mysterious button.

The resulting processors take the place of the analyzer, whose work is done, and remain part of the workspace, where they can be inspected, adjusted, replaced, or removed. Ctrl+Z brings the analyzer back.

![Diagnosis analyzer in the map, with two problems found and a proposed repair](assets/diagnosis.webp)

*Diagnosis listening to a test signal. It found two problems and proposes a repair, with the result before and after. Nothing is added to the map until you accept it.*

### Match

Match compares two audio signals and attempts to find processing configurations that bring their characteristics closer together.

The comparison explores properties such as spectral distribution, tonal characteristics, stereo behavior, and temporal characteristics.

RATA can evaluate possible processing configurations using its own DSP implementations and numerical optimization techniques.

The resulting configuration can serve as a starting point for:

- Approximating an instrumental tone.
- Matching the tonal character of two recordings.
- Exploring vocal processing.
- Comparing different sound design approaches.
- Understanding how different processors affect an audio signal.

This is not an exact reconstruction of the equipment or processing chain used to create a reference recording.

Different processing configurations can produce similar results, and some differences between signals cannot be reproduced using the available processors.

The goal is to find a useful approximation.

As with Diagnosis, an accepted chain takes the place of the Match node.

### Simplify Chain

Chains grow while you experiment. Select several processors and only processors, and *Simplify Chain* (Ctrl+M, or the context menu) looks for a shorter chain that does the same. It replaces the old one directly. Ctrl+Z brings it back.

- Processors that change nothing are removed, levels move into the processor next to them, and equalizers, filters, compressors, color corrections, transforms, and others of the same kind become one where that is possible.
- Nothing is taken on faith. Every proposal runs through the real processors and is compared with the original chain: sound from very quiet to far too loud, with masking taken into account, or a test picture with every color, edges, texture, and transparency.
- A proposal is only used when the difference stays below what can be told apart, and when it does not add latency.
- A chain that can't be shortened without a difference stays exactly as it is. That is usually the case when something distorts between two equalizers, for example.
- Analyzers, the Vocoder, a played Auto-Tune, and noise reduction with a learned profile are left alone.

### Assistance without removing control

Neither Diagnosis nor Match is intended to make artistic decisions on your behalf.

A distorted signal isn't necessarily a damaged signal.

An unusual tonal balance isn't necessarily an incorrect one.

And a reference recording isn't necessarily something that needs to be reproduced perfectly.

Sometimes the characteristics being identified are precisely what you wanted.

These instruments provide information, possible explanations, and processing suggestions.

The final decision remains yours.

## Variants

Complex configurations don't necessarily need to occupy a complex workspace.

Variants allow groups of connected nodes to be encapsulated within a single node, with multiple interchangeable positions containing their own internal configurations.

This makes it possible to prepare different processing structures without constantly rebuilding the surrounding graph.

A Variant might represent:

- Different guitar tones.
- Clean, rhythm, and lead configurations.
- Alternative voice processing chains.
- Different audiovisual scenes.
- Color grading alternatives.
- Independent effects configurations.
- Experimental processing variations.

Positions can be selected directly or assigned keyboard shortcuts.

The surrounding graph remains connected while its internal configuration changes.

This also makes it possible to organize an elaborate production into smaller, more understandable sections without requiring every internal processor to remain visible at all times.

Complexity can exist without necessarily being visible.

## Shared workspaces

Several computers of the same local network can work on one map. In the map's context menu, *Shared Workspace* shares yours under a name, or joins one of those being shared at that moment.

- Everybody sees the others' pointers and has full control of the map. The map stays on the host's computer. Whoever leaves gets their own map back as it was.
- Two people can work on the same node. A slider, node, or wire somebody is already moving is theirs until they let go, and the other person is told.
- Each person's library shows only their own devices. Once placed on the map, they belong to everyone's graph, so a microphone on one computer can go through processors and be heard on another one. Nodes of somebody who leaves stay on the map and come back to life when that computer returns.
- Each person has a Voice node: a microphone in, headphones out. It can be hidden but not deleted.
- There is a small chat in the corner, which fades when nothing happens.
- The host can remove people or ban their computer, by its address in the network.

Sound and pictures travel directly between the computers. In tests on one computer, sound took about 14 ms from a program through another RATA and back, and 720p60 pictures 38 to 46 ms. A real network adds its own delay.

A workspace can have a password, which is asked for when sharing it. Left empty, everybody in the network can join and use what is on the map.

- The map, the chat, the sound, and the pictures are always encrypted between the computers, with or without a password (X25519 and AES-256-GCM).
- The password itself never travels, and nothing that travels lets anyone try passwords on their own. After five wrong ones, a computer has to wait half a minute for each further try.
- Without a password nobody can listen in passively, but someone able to stand between two computers could pretend to be one of them. With a password they can't.
- The name of the workspace, the name of who shares it, and how many people are in it are visible to the whole network.
- This protocol was written for RATA and nobody else has reviewed it.

MIDI and the computer keyboard as an instrument stay on their own computer. Windows Firewall asks for permission the first time.

By default only one RATA can be open on a computer. *Customize → Allow Several RATA Open* changes that.

## Presets, notes, and workspace editing

RATA provides several tools to make larger configurations easier to manage:

- Reusable presets containing groups of nodes and their connections.
- Undo and Redo.
- Node insertion and replacement. On wires from several nodes, Insert adds one processor for all of them or one per source.
- Two ways to delete a node: joining what it connected (Del) or with its wires (Shift+Del).
- Duplicate in Parallel (Ctrl+Shift+D): the selected processors, encoders, or variants are copied beside the originals, connected to the same nodes before and after them.
- Node alignment tools.
- Searchable node library.
- Independent connection muting.
- Map annotations.
- Node-specific annotations.
- Parameter-specific annotations.
- Customizable workspace appearance.

The idea is to make experimentation reversible, configurations reusable, and complex workspaces easier to understand.

### Factory presets

RATA currently includes 65 factory presets covering different areas of audio and audiovisual production.

| Category | Examples |
|---|---|
| Voice | Clean Mic, Podcast Voice, Lead Vocal, Hard-Tuned Vocal, Monster Voice |
| Guitar: Clean & Crunch | Clean Guitar, Chorus Clean, Semi-Clean Guitar, Surf Tremolo |
| Guitar: High Gain & Fuzz | Pantera-style Rhythm, Castle Rat-style Fuzz, Sabbath-style Fuzz |
| Bass | Clean Bass, Bi-Amp Bass Rig, Bubble Bass, Doom Fuzz Bass |
| Studio & Creative | Practice Corner, Music Ducks Under Voice, Analyze What's Playing |
| Recording | Record My Screen, Record My Microphone, Record Screen + Camera |
| Camera & Looks | Camera Touch-Up, Black & White Film, VHS Tape, Vertical Video |
| Streaming | Stream My Camera, Stream My Screen, Stream Screen + Camera |
| Full Productions | One-Person Live Concert, Two-Person Podcast, Singer-Songwriter Session |

These presets are not intended to establish the correct way of using RATA.

They are starting points.

Factory presets can be modified just like other configurations, and their device references can use hardware roles to improve portability between computers.

Actual device assignments may still need adjustment depending on the available hardware.

### Annotations

A shared preset can contain not only a processing chain, but also explanations of why it was built that way.

Annotations can be used to:

- Explain signal flow.
- Describe processor settings.
- Document keyboard shortcuts.
- Identify important controls.
- Provide instructions for operating a configuration.
- Record experimental observations.
- Explain the relationship between different sections of a production.

I particularly like the idea that a processing configuration can also become its own documentation.

Someone who opens a complex preset shouldn't necessarily need to reverse-engineer its entire structure before understanding how to use it.

## Recording, export, and streaming

Recording and streaming are treated as destinations within the graph rather than isolated features.

Audio and video can be captured, processed, analyzed, monitored, composed, and prepared through independent nodes.

### Recording and export

RATA explores different recording workflows, including:

- Combined audiovisual recording.
- Independent audio and video exports.
- Multiple recording sources.
- Simultaneous combined and separate exports.
- Independent local monitoring.
- Recording of processed or alternative signal paths.

For example, a musical performance could be recorded together with its processed audio, while independent signals are preserved for further production.

Audio recording and export explore formats including WAV, RF64, FLAC, AAC, and MP3.

Video encoding and export include native Windows multimedia encoding and additional image-based or uncompressed recording approaches.

Recordings can be MP4 (H.264, HEVC, AV1, or AV2), AVI (Motion JPEG or uncompressed), or animated GIF. HEVC, AV1, and AV2 can be 8-bit, 10-bit, HDR10, or HLG.

An MP4 with video carries a timecode track that starts at the time of day the recording started, so editing programs can line up recordings of several computers or cameras. HDR10 files also say which display they were mastered for (BT.2020, D65, the peak set in Customize › HDR).

| Codec | Encoder |
|---|---|
| H.264, HEVC | The graphics card or Windows. |
| AV1 | RATA's own, or the graphics card where it has one. |
| AV2 | RATA's own. |

The graphics card's encoder is a separate circuit, not its shaders: AV1 needs one that has it (NVIDIA RTX 40 and later, AMD RX 7000 and later, Intel Arc). Without one, RATA's own encoder runs on the processor. No card encodes AV2 yet.

RATA's own AV1 and AV2 encoders run on the processor, and each picture comes out in the same call it goes in. On a Ryzen 7 4800H, AV1 took 5 to 8 ms for a 1080p picture, and AV2 5 to 13 ms. A very noisy camera in 1080p60 at a high bitrate can be too much for AV2 there.

> [!WARNING]
> AV2 is experimental. The standard was published recently and hardly any player opens it yet. RATA's pictures and video were compared, pixel by pixel, with the reference decoder of the Alliance for Open Media (AVM 1.0.0), and were the same. Don't use it for something you can't record again: you may not have a player for it.

The GIF encoder is part of RATA:

- Each picture has up to 256 colors of its own, chosen in a perceptual color space, or exactly its own colors when there are few enough.
- Only what changes between pictures is stored, so a screen recording with little movement stays small.
- Quality, number of colors, and dithering (none, pattern, or diffusion) decide between size and picture. At quality 100 no change is left out.
- It plays in a loop or once, and uses several cores.
- A GIF has no sound, and viewers play at most 50 pictures per second.

### Still images

The Image Encoder takes any picture of the graph, a composition included, and an Export node saves what it shows at that moment.

| Format | Depth | Notes |
|---|---|---|
| PNG | 8, 16, HDR | Lossless. |
| JPEG | 8 | Opens everywhere. |
| WebP | 8 | Lossless. |
| TIFF | 8, 16 | Lossless. |
| BMP | 8 | Uncompressed. |
| EXR | HDR | Linear light. |
| JPEG XL | 8, 16, HDR | Lossless at quality 100. |
| AVIF | 8, 10, HDR | AV1 inside. Not lossless, not even at 100. |
| AV2 | 8, 10, HDR | Experimental: AV2 inside an AVIF file. There is no standard for that yet. |

All of these encoders are part of RATA.

Available formats and encoding capabilities can depend on the selected configuration, operating system, and hardware.

### Live streaming

RATA includes native RTMP and RTMPS streaming support.

A live production can combine:

- Microphones.
- Musical instruments.
- Computer audio.
- Cameras.
- Desktop and window capture.
- Images and text.
- Audio processing chains.
- Video processing chains.
- Visual compositions.
- Independent monitoring.
- Local recording.

Streaming is another destination for the signals already flowing through the workspace.

The intention is to make distribution a natural extension of the existing graph rather than requiring an entirely separate audiovisual configuration.

Actual streaming compatibility depends on the destination service and its encoding requirements.

### Virtual camera

RATA also includes virtual camera integration, allowing compatible applications to receive a video composition prepared within the workspace.

Virtual camera availability depends on Windows support and the accompanying component.

This should not be confused with a system-wide virtual microphone.

RATA's ASIO integration is intended for compatible audio applications, while the virtual camera provides video integration with applications that support it.

## High-resolution screenshots

This feature exists because I got tired of manually cropping the Windows taskbar out of screenshots for my Patreon posts.

Apparently, finding a better keyboard shortcut would have been too reasonable.

Instead, I implemented a screenshot exporter.

### Not just a screenshot

Rather than copying pixels from the screen, RATA renders the workspace again onto an independent image surface.

The rendering resolution can reach up to four times the original resolution on each axis, producing up to sixteen times the number of pixels.

For example:

| Original rendering size | Potential export resolution |
|---|---|
| 1280 × 720 | 5120 × 2880 |
| 1920 × 1080 | 7680 × 4320 |
| 2560 × 1440 | 10240 × 5760 |

The actual resolution is selected adaptively according to image dimensions, pixel limits, and available memory.

Because the interface is rendered again instead of simply enlarging a conventional screenshot, text, connections, shapes, controls, and other graphical elements can retain substantially more definition.

Existing raster content, such as camera previews and background images, remains limited by its original available detail.

### Capture modes

**Full App**

Exports the application in its current visual configuration, including the workspace and any visible library or inspector panels.

Useful for demonstrating the interface, individual processors, analyzers, and their parameters.

**Map Only**

Automatically frames and exports the node graph, including regions outside the currently visible workspace.

Useful for documenting complex configurations without having to zoom out until their contents become unreadable.

Annotations and graphical elements are preserved, while transient selection and hover indicators are removed from the map export.

### Export formats

| Format | Implementation |
|---|---|
| PNG | Lossless encoding through Windows Imaging Component. |
| JPEG | Custom encoder, quality 100, with full 4:4:4 chroma sampling. |
| WebP | Custom lossless VP8L encoder. |
| JPEG XL | Custom encoder, lossless. |
| AVIF | Custom AV1 encoder, quality 100. |
| AV2 | Custom AV2 encoder, quality 100. Experimental. |
| TIFF | Custom encoder, lossless. |
| BMP | Uncompressed. |
| EXR | Custom encoder, linear light. |

Everything but PNG is encoded by the project itself. Formats that need more memory to encode may come out at a somewhat lower resolution when the map is very large.

After rendering, image encoding and saving are performed in a separate thread.

Screenshots are automatically named and saved in RATA's screenshots location within the user's Pictures folder.

### Why bother?

Beyond saving myself the trouble of cropping screenshots, this has turned into a useful way of sharing:

- Processing configurations.
- Annotated signal flow diagrams.
- Factory presets.
- Audiovisual production setups.
- Experimental results.
- Educational material.
- Technical documentation.
- Ridiculously large pictures of RATA itself.

The workspace can become both the tool used to build a configuration and the document used to explain it.

It's also one of my favorite additions to the project.

## Native by design

RATA follows the same general development philosophy as LAD:

- Written in C99.
- Native Windows APIs.
- Direct control over audio and video processing.
- ASIO and WASAPI for audio integration.
- Direct3D 11 and Media Foundation for multimedia processing.
- No third-party application frameworks or external runtime dependencies.
- Custom DSP and analytical algorithms.
- Custom graphical interface.
- Custom image encoders, from PNG to JPEG XL and AVIF.
- Custom AV1 and AV2 video encoders.
- Performance-conscious implementation.
- Resource usage that scales with the work being performed.

I enjoy understanding what happens underneath the abstractions and building things from the ground up whenever it makes sense.

### Graphics

RATA features a custom graphical interface with a Direct3D 11 rendering backend alongside its CPU rendering path.

The graphical implementation covers the workspace, nodes, connections, controls, text, analytical visualizations, annotations, and other interface elements.

Having control over the graphical implementation also makes features such as independent high-resolution workspace rendering possible.

### Resource usage

I like the idea that an application can offer a considerable amount of functionality without requiring a considerable amount of storage or memory.

A feature that isn't being used shouldn't necessarily occupy resources, and complexity that isn't needed shouldn't necessarily be visible.

This doesn't mean RATA should avoid consuming resources when they are genuinely useful.

Rendering a massive image, encoding several video sources, performing complex DSP, or numerically optimizing a processing configuration obviously requires computational work.

I'd simply prefer those resources to be used when they're actually needed.

### Large projects

A map can hold up to 4096 nodes and 16384 wires, with up to 256 ASIO buses, so a studio, a station, or a set with many cameras and microphones fits in one.

The map shows what was drawn. What runs is a plan RATA works out from it, like a compiler does with code:

- Nodes of one device share its stream.
- Processors without sound rest, and so does everything that leads nowhere. A chain nobody hears wakes up only as far as the node that is open, and analyzers are always fed.
- Processors that do the same to the same sound are worked out once, and so are equal filters that end up in one mix, whatever the level and pan of the fader behind each.
- Up to 8 compressors, gates, or EQs with different settings and different sounds are calculated together in one vector register, and separated again without any difference.
- Encoders with the same picture compose it once, and views covered by others are not drawn.
- The map draws what can be seen at each distance, down to 4%.

**Customize > Performance** has the level, with the idea of the `-O` of a compiler:

| Level | What it does |
| --- | --- |
| O0 | Everything is worked out as drawn. |
| O1 | Nothing needless: shared devices, silence and dead ends rest. |
| O2 | The default. The same result with less work: what is equal is merged and what is different is calculated together. |
| O3 | Nearly the same result: settings less than 1% apart count as equal, reverbs and delays are merged into one before a mix, and many plans are tried to find the cheapest. |

Each technique can be switched on its own, and the cores for the sound, the detail, and the frame rate of the map can be set.

As an example, on a laptop with 16 logical processors, with blocks of 64 samples at 48 kHz:

| Map | O0 | O2 |
| --- | --- | --- |
| 60 microphones, each with a compressor, two equal EQs and its own fader and pan | 0.87 cores | 0.50 cores |
| 200 microphones with a gate, two EQs, a compressor, a gain and a limiter each, nearly all with different settings (1401 nodes) | 4.9 cores | 3.2 to 3.8 cores |
| 3 encoders with the same 1080p60 picture | 3.5 cores | 2.1 cores |

The sound of the second was identical at both levels; that of the first differed by less than -150 dB, the rounding of the numbers.

On the same laptop, two ASIO buses of 128 channels each way, every pair with a gate, an EQ, a compressor, and a gain (516 nodes), took 1.2 cores with blocks of 128 samples.

### Audio engine diagnostics

RATA includes internal audio engine statistics intended to provide information about real-time processing behavior.

Depending on the device and configuration, these include:

- Average and peak processing load.
- Processing deadline overruns.
- Engine stalls.
- Buffer underruns and overruns.
- Device clock drift.
- Latency estimates.
- Audio dropouts.

These measurements can provide useful information when evaluating a processing configuration, particularly when working with small audio buffers or multiple devices.

Low overall CPU usage alone does not necessarily guarantee stable real-time audio processing.

Actual performance depends on hardware, drivers, buffer sizes, processing configurations, and the operating system.

Sometimes implementing a feature means finding a simpler solution.

Sometimes it means spending several hours implementing something that probably already exists somewhere.

Either way, I usually learn something interesting.

## What can you do with RATA?

Whatever the available nodes allow you to build.

Some possible use cases include:

### Music and sound design

- Real-time instrument processing and monitoring.
- Guitar and bass sound design.
- Custom audio routing configurations.
- Audio routing between applications.
- Musical and DSP experimentation.
- Real-time voice transformations.
- Reference-based sound matching.
- Audio diagnosis and corrective processing.

### Audio analysis

- Pitch and tonal analysis.
- Spectral analysis.
- Loudness monitoring.
- Stereo and phase analysis.
- Comparing different processing configurations.
- Investigating signal characteristics.

### Audiovisual production

- Recording musical performances.
- Podcast production.
- Screen and camera recording.
- Live streaming.
- Audiovisual composition.
- Virtual camera production.
- Independent audio and video capture.
- Preparing media for further production.

### Visual analysis

- Color correction and analysis.
- Exposure and focus monitoring.
- Color palette exploration.
- Visual composition studies.
- Computational visual attention analysis.

### Documentation and education

- Annotated audiovisual configurations.
- Visual explanations of signal flow.
- Interactive processing presets.
- High-resolution workspace exports.
- Demonstrations of audio and video processing concepts.

### Other extremely important applications

- Making perfectly normal songs sound completely ridiculous.
- Spending more time configuring an effect than actually playing guitar.
- Avoiding the inconvenience of cropping the Windows taskbar.
- Looking at a llama while an unnecessarily elaborate audiovisual production runs in the background.

This is not intended to be a definitive feature list.

By the time you read this, there might already be something else in there.

## Download

Precompiled binaries can be found in the repository's [bin directory](https://github.com/alvin-wrn/rata/tree/main/bin).

You can also download the entire repository:

[Download RATA as ZIP](https://github.com/alvin-wrn/rata/archive/refs/heads/main.zip)

Alternatively, you can clone the repository and build the application yourself.

The distributed binaries currently include:

| File | Purpose |
|---|---|
| `rata.exe` | Main application. |
| `RataAsio32.dll` | 32-bit ASIO driver component. |
| `RataAsio64.dll` | 64-bit ASIO driver component. |
| `RataCam64.dll` | Virtual camera component. |
| `Presets/` | Included factory presets. |

Keep the distributed files together, as some functionality requires the accompanying components.

Certain features may require component registration, administrator permissions, compatible Windows APIs, or appropriate hardware support.

Please refer to the security notice at the beginning of this README before running the distributed binaries.

## Building from source

RATA is developed for Windows using C99 and native system APIs.

Clone the repository:

    git clone https://github.com/alvin-wrn/rata.git
    cd rata

Run the included Windows build script:

    build.bat

Refer to the build script for the current compiler requirements, paths, and generated binaries.

The source code is organized into modules covering areas such as:

- Audio processing and routing.
- Audio drivers and device integration.
- DSP processors and analytical algorithms.
- Video capture and processing.
- Encoding and multimedia distribution.
- Graph and workspace management.
- Presets and configuration handling.
- Graphical interface and rendering.
- Image export.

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

Automated processing suggestions should be evaluated according to the intended sound or visual result rather than accepted as universally correct solutions.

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

If you find something useful here, enjoy following the project's development, or would like to support whatever questionable engineering decisions I make next, you can find me on Patreon.

Your support is always appreciated, never expected. ♡

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-EAB308?style=for-the-badge&logo=patreon&logoColor=black)](https://www.patreon.com/c/alvin_wrn)

## A brief history of the rat

RATA was originally born from [Light Audio Driver (LAD)](https://github.com/alvin-wrn/lad).

The initial motivation was simply to create an interface that I genuinely enjoyed using.

I wanted a clean canvas, configurable visual elements, and the ability to hide anything I didn't need.

Initially named Random Audio Tools & ASIO, RATA became a place where I could experiment more freely without being restricted to LAD's original purpose.

Audio routing gradually led to signal processing, musical transformations, and increasingly configurable effects.

The inability to conveniently record processed ASIO audio led to screen capture.

Screen capture led to camera capture, video processing, visual composition, recording, streaming, and eventually a virtual camera.

Increasingly elaborate configurations led to presets, annotations, Undo/Redo, and Variants.

Curiosity about the signals being processed led to analytical instruments exploring everything from frequency spectra to musical scales, color harmony, and visual attention.

Those instruments eventually led to Diagnosis and Match, allowing analysis to participate in the construction of processing solutions.

And being annoyed by the Windows taskbar led to a high-resolution graphical exporter with custom image encoders.

Looking back, very little of this was planned.

Most of the application exists because I encountered a small inconvenience, became curious about something, or wanted to try an interesting idea.

The solutions occasionally ended up being considerably more elaborate than the original problems.

Eventually, Random Audio Tools & ASIO no longer seemed like an accurate description of what the project had become.

And so, it became Random Audiovisual Tools & Analyzers.

The name changed.

The philosophy didn't.

## What comes next?

Whatever happens to catch my attention.

RATA doesn't have a fixed roadmap, a permanent feature list, or a particular destination it needs to reach.

There are still plenty of things I'd like to explore, algorithms I'd like to refine, and existing features I'd like to improve.

There are also ideas I've considered implementing and ultimately decided against.

Being able to build something doesn't necessarily mean I would enjoy using it.

RATA doesn't need to become everything, and it doesn't need to replace everything.

Some experiments may become permanent additions.

Others might be rewritten, removed, or eventually become independent projects.

Not every idea needs to become a product, and not every experiment needs to have a practical purpose.

That's what RATA is for.

For now, I just want to keep building something I genuinely enjoy using.

---

*Welcome to the rat's laboratory.* 🐀
