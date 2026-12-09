/*
 *  This file is part of midi66.
 *
 *  midi66 is free software; you can redistribute it and/or modify it under the
 *  terms of the GNU General Public License as published by the Free Software
 *  Foundation; either version 2 of the License, or (at your option) any later
 *  version.
 *
 *  midi66 is distributed in the hope that it will be useful, but WITHOUT ANY
 *  WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 *  FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
 *  details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with midi66; if not, write to the Free Software Foundation, Inc., 59 Temple
 *  Place, Suite 330, Boston, MA  02111-1307  USA
 */

/**
 * \file          transcript.cpp
 *
 *  This module declares/defines the base class for MIDI files.
 *
 * \library       midi66
 * \author        Chris Ahlstrom
 * \date          2026-11-07
 * \updates       2026-12-04
 * \license       GNU GPLv2 or above
 *
 *  The format of text-based MIDI transcript file is as follows, and the
 *  "magic" line "%Midi66 Transcript" is checked for validity. There are
 *  two formats, called "plain" and "fancy":
 *
 *      %Midi66 Transcript
 *      %Style plain
 *      MThd smf=1 tracks=1 ppqn=192
 *      MTrk bytes=76
 *      0 Meta 0xFF 0x03 0x09 0x54 0x65 0x6D 0x31 0x30 # Seq Name
 *      0 Meta 0xFF 0x59 0x02 0x00 0x00 # Key Signature
 *      0 Meta 0xFF 0x58 0x04 0x04 0x02 0x18 0x08 # Time Signature
 *      0 Meta 0xFF 0x51 0x03 0x07 0x62 0x1E # Set Tempo
 *      0 ProgChange chan=0 prog=35 # Fretless Bass
 *      0 CtrlChange chan=0 ctrl=7 level=120 # Volume
 *      768 Meta 0xFF 0x2F 0x00 # End of Track
 *
 *      %Midi66 Transcript
 *      %Style fancy
 *      MThd smf=1 tracks=2 ppqn=192
 *      MTrk bytes=161
 *      0 Meta SeqNumber 0
 *      0 Meta TrackName 'One Bar'
 *      0 Meta TextEvent 'Just a simple example.'
 *      0 Meta SetTempo bpm=80
 *      0 Meta TimeSig 3/4 cc=24 bb=8
 *      0 ProgChange chan=0 prog=35 # Fretless Bass
 *      0 CtrlChange chan=0 ctrl=7 level=120 # Volume
 *      0 NoteOn chan=1 note=64 vel=125 # E4
 *      46 NoteOff chan=1 note=64 vel=100 # E4
 *
 *  Note that the formats of ProgChange and CtrlChange are the same
 *  in both formats.
 *
 *  Blank lines and comments ("# etc.") are ignored, and newlines are
 *  stripped. See cfg66's util::file_read_lines() function.
 *
 *  Running status:
 *
 *      One issue is that older Seq66 ".midi" files do not count the last
 *      "SeqSpec" track. Another issue seems to be with files that use running
 *      status...  mftranscript changes these to normal events, adding the
 *      status byte for each message.
 *
 *      For the reset.mid file: testmode.midi shows the b0 status byte
 *      (**) four times, but reset.mid shows it one time in this clip:
 *
 *          00000057: b0  . **  00000057: b0  . **
 *          00000058: 07  .     00000058: 07  .
 *          00000059: 7f  .     00000059: 7f  .
 *          0000005a: 00  .     0000005a: 00  .
 *          0000005b: b0  . **  0000005b: 79  y
 *          0000005c: 79  y     0000005c: 00  .
 *          0000005d: 00  .     0000005d: 64  d
 *          0000005e: 64  d     0000005e: 7b  {
 *          0000005f: b0  . **  0000005f: 00  .
 *          00000060: 7b  {     00000060: 64  d
 *          00000061: 00  .     00000061: 00  .
 *          00000062: 64  d     00000062: 00  .
 *          00000063: b0  . **  00000063: 00  .
 *          00000064: 00  .     00000064: ff  .
 *          00000065: 00  .     00000065: 2f  /
 *          00000066: 00  .     00000066: 00  .
 *          00000067: ff  .
 *          00000068: 2f  /
 *          00000069: 00  .
 *
 *      See http://midi.teragonaudio.com/tech/midispec/run.htm
 *
 *      Also see src/midi/file.cpp banner.
 */

#include <fstream>                      /* std::ifstream & std::ofstream    */
#include <memory>                       /* std::unique_ptr<>                */

#include "midi/eventspecs.hpp"          /* midi::midi_event_to_string() etc */
#include "midi/song.hpp"                /* midi::song class ("tune")        */
#include "midi/transcript.hpp"          /* midi::transcript R/W class       */
#include "util/filefunctions.hpp"       /* util::file_read_lines(), etc     */
#include "util/msgfunctions.hpp"        /* util::status_message(), etc      */
#include "util/strfunctions.hpp"        /* util::starts_with(), etc         */

/**
 * EXPERIMENTAL
 */

#define MIDI66_USE_CONTINUATION_CHARACTER

namespace midi
{

/**
 *  Principal constructor.
 *
 * \param filespec
 *      Provides the name of the MIDI file to be read or written. This is the
 *      full path including the file-name.
 *
 * \param p
 *      Provides a mandatory player object, which wll hold some important
 *      global parameters (BPM, PPQN, etc.) about the file.
 *
 * Note that some members are initialized "in-class".
 */

transcript::transcript
(
    const std::string & filespec,
    song & s
) :
    midi::filebase  (filespec, s),
    m_lines         ()
{
    s.file_name(filespec);
}

/**
 *  A rote destructor.
 */

transcript::~transcript ()
{
    // empty body
}

/**
 *  Read the lines from the *.transcript file to create the contents
 *  of a sone (MIDI tune).
 *
 * Finalizing the track:
 *
 *      We finalize the track which installs the pointer in the song [tune()].
 *      Note: it is imperative that we do not delete the pointer; it will be
 *      installed into a container of shared pointers. We do null it out to
 *      indicate it is processed.
 */

bool
transcript::parse (const std::string & tag)
{
    (void) tag;

    bool result { util::file_read_lines(file_spec(), lines(), true) };
    if (result)
    {
        int base { 0 };
        result = lines().size() >= 4;
        if (result)
        {
            std::string line0 { lines()[0] };
            std::string magicstr { magic_string() };
            result = line0 == magicstr;
            if (result)
            {
                lib66::tokenization tokens { util::tokenize(lines()[1]) };
                if (tokens[0] == "%Style")
                {
                    bool isplain { tokens[1] == "plain" };
                    set_spec_fancy(! isplain);
                    ++base;
                }
                else
                    set_spec_fancy(false);
            }
            else
            {
                std::string msg { "Unmatched magic string '" };
                msg += magicstr;
                msg += "'!";
                (void) set_error(msg);
            }
        }
        if (result)
        {
            result = util::starts_with(lines()[base + 1], tune().MThdString());
            if (! result)
            {
                std::string msg { tune().MThdString() + " not present!" };
                (void) set_error(msg);
            }
        }
        if (result)
        {
            midi::track * trk { nullptr };              /* a raw pointer    */
            int trkcounter { 0 };                       /* 1st trk pending  */
            bool got_track { false };
            bool had_continuation { false };            /* found a "\"?     */
            std::string continuation_line;              /* accumulate lines */
            std::string bareline;                       /* trimmed line     */
            int smffmt, trackct, ppq;
            string_to_midi_header(lines()[base + 1], smffmt, trackct, ppq);
            tune().set_song_header(smffmt, trackct, ppq);
            for (/*const*/ auto & eventline : lines())
            {
                bool backslash { eventline.back() == '\\' };
                if (backslash)
                {
                    (void) util::get_continuation_line(eventline, bareline);
                    if (! had_continuation)
                        continuation_line.clear();

                    continuation_line += bareline;
                    continuation_line += " ";
                    had_continuation = true;
                    continue;
                }
                else
                {
                    if (had_continuation)
                    {
                        // continuation_line += bareline;
                        continuation_line += eventline;
                        eventline = continuation_line;
                        had_continuation = false;
                    }
                }
                if (util::starts_with(eventline, "MTrk"))
                {
                    got_track = true;
                    trk = create_track();
                }
                else
                {
                    if (! got_track)
                        continue;

                    midi::event ev = string_to_midi_event(eventline);
                    if (ev.is_valid())
                    {
                        if (not_nullptr(trk))           /* safety first!    */
                        {
                            trk->add_event(ev);
                        }
                        else
                        {
                            std::string msg { "Track " };
                            msg += std::to_string(trkcounter);
                            msg += "failed!";
                            (void) set_error(msg);
                            break;                      /* what to do here? */
                        }

                        if (ev.is_end_of_track())
                        {
                            /*
                             * See note in function banner.
                             */

                            if (finalize_track(trk, trkcounter))
                            {
                                ++trkcounter;
                                trk = nullptr;
                            }
                            else
                            {
                                delete trk;
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    return result;
}

bool
transcript::write (bool eventsonly)
{
    (void) eventsonly;

    lib66::tokenization all_lines;
    all_lines.push_back(magic_string());
    if (spec_fancy())
        all_lines.push_back(fancy_style());
    else
        all_lines.push_back(plain_style());

    all_lines.push_back("\n");

    int smffmt, trackct, ppq;
    tune().get_song_header(smffmt, trackct, ppq);

    std::string hdr { midi::midi_header_to_string(smffmt, trackct, ppq) };
    all_lines.push_back(hdr);
    all_lines.push_back("\n");

    const tracklist & trklist { tune().track_list() };
    const tracklist::container & tracks { trklist.tracks() };
    bool result { tracks.size() > 0 };
    for (const midi::track::pointer & trk : tracks)
    {
        lib66::tokenization trkevents { midi_track_to_lines(*trk) };
        for (const auto & line : trkevents)
        {
#if defined MIDI66_USE_CONTINUATION_CHARACTER
            lib66::tokenization continlines;
            (void) util::make_continuation_lines(line, continlines);
            for (const auto & el : continlines)
                all_lines.push_back(el);
#else
            all_lines.push_back(line);
#endif
        }
        all_lines.push_back("\n");
    }
    all_lines.push_back("# vim: ft=sh\n");

#if defined PLATFORM_DEBUG_TMI
    printf("SONG DUMP\n");
    for (const auto & line : all_lines)
        printf("%s", CSTR(line));           /* line already has a newline   */
#endif

    result = util::file_write_lines(file_spec(), all_lines);
    return result;
}

bool
transcript::set_error (const std::string & msg)
{
    std::string errmsg { file_spec() };
    errmsg += ": ";
    errmsg += msg;
    return filebase::set_error(errmsg);
}

/*-------------------------------------------------------------------------
 * Free functions
 *-------------------------------------------------------------------------*/

/**
 *  Read an existing "*.transcript" file into a song object.
 *
 *  If desired, one can use song::print_tracks() to verify visually
 *  the results of the read.
 */

bool
read_midi_transcript (const std::string & transcriptfile, song & s)
{
    midi::transcript t(transcriptfile, s);
    bool result { t.parse("transcript") };
    if (result)
    {
        util::status_message("Success", transcriptfile);
    }
    else
    {
        util::error_message(t.error_message());
    }
    return result;
}

/**
 *  This function assumes that a song object has been filled by a function
 *  such as: song::read_midi_file() [see to_text_test() in the spectest
 *  program.]
 */

bool
write_midi_transcript (const std::string & transcriptfile, const song & s)
{
    song & nc_s { const_cast<song &>(s) };      /* hmmmmmmmm */
    midi::transcript t(transcriptfile, nc_s);
    bool result { t.write() };
    if (result)
    {
        util::status_message("Success", transcriptfile);
    }
    else
    {
        util::error_message(t.error_message());
    }
    return result;
}

#if 0   // defined USE_SUPPLEMENTAL_QRPNFRAME_CODE

    midimacros m_macro_events;

    midimacro read_midi_data (const std::string & fn)
    {
        return m_macro_events.read_midi_data(fn);
    }

/**
 *      "Sysex file (*.syx *.sysex)"
 *      ";;Raw file (*.raw)"
 *      ";;Macro file (*.macro *.macros)"
 *
 * We don't need to save the data, which might be huge,
 * whether it's a ".syx" file or ".macro" file.
 *
 * We save the file specification instead.
 */

bool
slot_load_file (const std::string & selectedfile)
{
    bool result { ! selectedfile.empty() };
    if (result)
    {
        midimacros & mco { m_macro_events () };
        midimacro macdata { /*mco.*/ read_midi_data(selectedfile) };
        result = macdata.is_valid();
        if (result)
        {
            std::string base    // TODO: ALREADY SET IN read_midi_data()
            {
                filename_base(selectedfile, true)           /* nix .ext */
            };
            std::string s { "file: " };
            s += selectedfile;  // DITTO
            set_file_name(s);   //set_plaintext_msg(s);
            other_macro_tokens().clear();                   /* be safe  */
            other_macro_tokens().push_back(base);           /* macnam   */
            other_macro_tokens().push_back(s);              /* macfile  */

            /*
             * The "arbitrary macro". Then set the file-name and
             * the raw data buffer. The "other" vector will
             * contain the macro-name and the file-name for use
             * in saving the data.
             */

            macro_filename(s);
        }
    }
}

/**
 *  Whenever we need the data from a macro with a value that is
 *  a filename, we need to read the file.
 *
 *      "Sysex file (*.syx)"
 *      ";;Macro file (*.macro)"
 */

bool
slot_save_file (const std::string & selectedfile)
{
    bool result { ! selectedfile.empty() };
    if (result)
    {
        midicontrolout & mco { perf().midi_control_out() };
        if (other_macro_in_force())
        {
            midimacro mac(other_macro_tokens());
            std::string macnam { macro_name() };
            midibytes byts { mco.expand_midimacro(mac) };
            int sz { int(byts.size()) };
            std::string bcs { std::to_string(sz) };
            ui->line_edit_byte_count->setText(qt(bcs));
            result = sz > 0;
            if (result)
            {
                mac.name(macnam);
                result = mco.write_midi_data(mac, selectedfile);
            }
        }
        else
        {
            /*
             * TODO: The macro is not yet added to the mco unless we
             * do a create-macro operation. A mco.expand_macro(macnam)
             * is not possible until then. Unless we write a function
             * to use the.....
             */

            rpn r(rpn_info());
            std::string macnam { macro_name() };
            int macchannel { m_rpn_channel };
            tokenization name_and_data
            {
                r.create_rpn_macro_string(macnam, macchannel)
            };
            if (name_and_data.size() < 2)
                return;

            r.name(macnam);

            /*
             * Usually the macro is already expanded, and this
             * call has no effect, unless that macro is not in
             * the 'ctrl' file.
             *
             * (void) mco.expand_macro(macnam);
             */

            (void) mco.expand_midimacro(r);
            result = mco.write_midi_data(r, selectedfile);
        }
        if (! result)
            set_plaintext_msg("Error sending macro");
    }
    s_show_slot(__FUNCTION__);
}

More to consider:

qrpnframe::slot_create_macro ()
qrpnframe::set_macro_name (const QString & name)
qrpnframe::slot_delete_macro ()
qrpnframe::modify_macro ()
qrpnframe::send_rpn_macro ()
qrpnframe::send_other_macro ()
qrpnframe::insert_rpn_macro ()
qrpnframe::insert_other_macro ()
qrpnframe::insert_file_macro ()

#endif      // defined USE_SUPPLEMENTAL_QRPNFRAME_CODE

}           // namespace midi

/*
 * transcript.cpp
 *
 * vim: sw=4 ts=4 wm=4 et ft=cpp
 */
