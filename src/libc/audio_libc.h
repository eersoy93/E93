/* DESCRIPTION: E93 C Library Audio Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef AUDIO_LIBC_H
#define AUDIO_LIBC_H

// The AUDIODEVS command: lists the audio devices and their drivers, the
// PC speaker and the Sound Blaster; /V shows the mixer of the latter too
void audio_devices_command(char * arguments);

// The AUDIOTEST command: plays a test sound on each audio device that was
// found, or on the one that the argument (SPEAKER, or SB or SB16) names, and
// tells whether it worked
void audio_test_command(char * arguments);

#endif
