#ifndef BUILTIN_DECODERS_H
#define BUILTIN_DECODERS_H

// Decoders for builds without libsndfile (the browser build): Ogg Vorbis
// through libvorbisfile (Emscripten's vorbis port) and uncompressed PCM WAV.
// QCDE's sounds and music are almost all Ogg Vorbis, with a few WAVs.

#include "i_soundinternal.h"

#ifdef HAVE_VORBISFILE

#include <vorbis/vorbisfile.h>

struct VorbisDecoder : public SoundDecoder
{
    virtual void getInfo(int *samplerate, ChannelConfig *chans, SampleType *type);
    virtual size_t read(char *buffer, size_t bytes);
    virtual bool seek(size_t ms_offset, bool ms, bool mayrestart) override;
    virtual size_t getSampleOffset();
    virtual size_t getSampleLength();

    VorbisDecoder() : Reader(NULL), Opened(false) { }
    virtual ~VorbisDecoder();

protected:
    virtual bool open(FileReader *reader);

private:
    FileReader *Reader;
    long StartPos;
    long Length;
    OggVorbis_File File;
    vorbis_info *Info;
    bool Opened;

    static size_t cb_read(void *ptr, size_t size, size_t nmemb, void *user);
    static int cb_seek(void *user, ogg_int64_t offset, int whence);
    static long cb_tell(void *user);
};

#endif

// RIFF WAVE, PCM 8/16-bit, mono or stereo.
struct WavDecoder : public SoundDecoder
{
    virtual void getInfo(int *samplerate, ChannelConfig *chans, SampleType *type);
    virtual size_t read(char *buffer, size_t bytes);
    virtual bool seek(size_t ms_offset, bool ms, bool mayrestart) override;
    virtual size_t getSampleOffset();
    virtual size_t getSampleLength();

    WavDecoder() : Reader(NULL) { }

protected:
    virtual bool open(FileReader *reader);

private:
    FileReader *Reader;
    long DataStart, DataSize, DataPos;
    int SampleRate, Channels, Bits;
};

#endif
