// Decoders for builds without libsndfile (the browser build). See
// builtin_decoders.h.

#include <string.h>
#include "builtin_decoders.h"
#include "files.h"
#include "m_swap.h"

#ifdef HAVE_VORBISFILE

//==========================================================================
//
// Ogg Vorbis via libvorbisfile
//
//==========================================================================

size_t VorbisDecoder::cb_read(void *ptr, size_t size, size_t nmemb, void *user)
{
	VorbisDecoder *self = (VorbisDecoder *)user;
	long want = (long)(size * nmemb);
	long left = self->Length - (self->Reader->Tell() - self->StartPos);
	if (want > left) want = left;
	if (want <= 0) return 0;
	long got = self->Reader->Read(ptr, want);
	return got > 0 ? got / size : 0;
}

int VorbisDecoder::cb_seek(void *user, ogg_int64_t offset, int whence)
{
	VorbisDecoder *self = (VorbisDecoder *)user;
	long target;
	switch (whence)
	{
	case SEEK_SET: target = self->StartPos + (long)offset; break;
	case SEEK_CUR: target = self->Reader->Tell() + (long)offset; break;
	case SEEK_END: target = self->StartPos + self->Length + (long)offset; break;
	default: return -1;
	}
	if (target < self->StartPos || target > self->StartPos + self->Length) return -1;
	return self->Reader->Seek(target, SEEK_SET) == 0 ? 0 : -1;
}

long VorbisDecoder::cb_tell(void *user)
{
	VorbisDecoder *self = (VorbisDecoder *)user;
	return self->Reader->Tell() - self->StartPos;
}

bool VorbisDecoder::open(FileReader *reader)
{
	// Quick check before handing the data to vorbisfile.
	char magic[4];
	long pos = reader->Tell();
	if (reader->Read(magic, 4) != 4 || memcmp(magic, "OggS", 4) != 0)
	{
		reader->Seek(pos, SEEK_SET);
		return false;
	}
	reader->Seek(pos, SEEK_SET);

	Reader = reader;
	StartPos = pos;
	Length = reader->GetLength() - pos;

	ov_callbacks cb = { cb_read, cb_seek, NULL, cb_tell };
	if (ov_open_callbacks(this, &File, NULL, 0, cb) != 0)
	{
		reader->Seek(pos, SEEK_SET);
		return false;
	}
	Info = ov_info(&File, -1);
	if (Info == NULL || (Info->channels != 1 && Info->channels != 2))
	{
		ov_clear(&File);
		reader->Seek(pos, SEEK_SET);
		return false;
	}
	Opened = true;
	return true;
}

VorbisDecoder::~VorbisDecoder()
{
	if (Opened) ov_clear(&File);
}

void VorbisDecoder::getInfo(int *samplerate, ChannelConfig *chans, SampleType *type)
{
	*samplerate = Info->rate;
	*chans = Info->channels == 2 ? ChannelConfig_Stereo : ChannelConfig_Mono;
	*type = SampleType_Int16;
}

size_t VorbisDecoder::read(char *buffer, size_t bytes)
{
	size_t total = 0;
	int section;
	while (total < bytes)
	{
		// 16-bit signed little-endian output, like the sndfile decoder.
		long got = ov_read(&File, buffer + total, (int)(bytes - total), 0, 2, 1, &section);
		if (got == OV_HOLE) continue;	// a gap in the stream; keep going
		if (got <= 0) break;
		total += got;
	}
	return total;
}

bool VorbisDecoder::seek(size_t ms_offset, bool ms, bool /*mayrestart*/)
{
	ogg_int64_t frame = ms ? (ogg_int64_t)((double)ms_offset / 1000. * Info->rate) : (ogg_int64_t)ms_offset;
	return ov_pcm_seek(&File, frame) == 0;
}

size_t VorbisDecoder::getSampleOffset()
{
	ogg_int64_t p = ov_pcm_tell(&File);
	return p > 0 ? (size_t)p : 0;
}

size_t VorbisDecoder::getSampleLength()
{
	ogg_int64_t n = ov_pcm_total(&File, -1);
	return n > 0 ? (size_t)n : 0;
}

#endif

//==========================================================================
//
// RIFF WAVE (PCM)
//
//==========================================================================

bool WavDecoder::open(FileReader *reader)
{
	long pos = reader->Tell();
	BYTE hdr[12];
	if (reader->Read(hdr, 12) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0)
	{
		reader->Seek(pos, SEEK_SET);
		return false;
	}

	bool havefmt = false;
	for (;;)
	{
		BYTE chunk[8];
		if (reader->Read(chunk, 8) != 8) break;
		DWORD size = chunk[4] | (chunk[5] << 8) | (chunk[6] << 16) | ((DWORD)chunk[7] << 24);
		if (memcmp(chunk, "fmt ", 4) == 0 && size >= 16)
		{
			BYTE fmt[16];
			if (reader->Read(fmt, 16) != 16) break;
			int format = fmt[0] | (fmt[1] << 8);
			Channels = fmt[2] | (fmt[3] << 8);
			SampleRate = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16) | (fmt[7] << 24);
			Bits = fmt[14] | (fmt[15] << 8);
			if (format != 1 || (Channels != 1 && Channels != 2) || (Bits != 8 && Bits != 16)) break;	// PCM only
			havefmt = true;
			reader->Seek(size - 16 + (size & 1), SEEK_CUR);
		}
		else if (memcmp(chunk, "data", 4) == 0 && havefmt)
		{
			Reader = reader;
			DataStart = reader->Tell();
			DataSize = (long)size;
			long avail = reader->GetLength() - DataStart;
			if (DataSize > avail) DataSize = avail;
			DataPos = 0;
			return true;
		}
		else
		{
			reader->Seek(size + (size & 1), SEEK_CUR);	// chunks are word-aligned
		}
	}
	reader->Seek(pos, SEEK_SET);
	return false;
}

void WavDecoder::getInfo(int *samplerate, ChannelConfig *chans, SampleType *type)
{
	*samplerate = SampleRate;
	*chans = Channels == 2 ? ChannelConfig_Stereo : ChannelConfig_Mono;
	*type = Bits == 8 ? SampleType_UInt8 : SampleType_Int16;
}

size_t WavDecoder::read(char *buffer, size_t bytes)
{
	long left = DataSize - DataPos;
	if ((long)bytes > left) bytes = left;
	if (bytes == 0) return 0;
	Reader->Seek(DataStart + DataPos, SEEK_SET);
	long got = Reader->Read(buffer, (long)bytes);
	if (got <= 0) return 0;
	DataPos += got;
	return got;
}

bool WavDecoder::seek(size_t ms_offset, bool ms, bool /*mayrestart*/)
{
	size_t frame = ms ? (size_t)((double)ms_offset / 1000. * SampleRate) : ms_offset;
	long byte = (long)(frame * Channels * (Bits / 8));
	if (byte > DataSize) return false;
	DataPos = byte;
	return true;
}

size_t WavDecoder::getSampleOffset()
{
	return DataPos / (Channels * (Bits / 8));
}

size_t WavDecoder::getSampleLength()
{
	return DataSize / (Channels * (Bits / 8));
}
