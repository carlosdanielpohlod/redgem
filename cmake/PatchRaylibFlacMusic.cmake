# Script mode, run in raylib's sources once they are fetched (everywhere): what a FLAC file needs to
# play as music. Running it twice changes nothing.
#   - Its stream is of 16-bit samples, whatever the file holds. raylib always decodes it to 16 bits
#     but took the stream's sample size from the file (24 bits aside), so an 8-bit or 12-bit file was
#     decoded past the end of its buffer, and a 20-bit or 32-bit one played as noise.
#   - A file cut off before its first sounds is refused. Its header still says how long it was, so
#     raylib took it and then read nothing from its start again and again, for ever.
#   - A file whose header leaves its length out (as one written to a pipe does) has it counted.
#     raylib took it for an empty one and did not play it.
#   cmake -P PatchRaylibFlacMusic.cmake      (in raylib's source folder)
set(audio_file "src/raudio.c")

# Puts `after` in place of every `before`, unless `after` is there already.
function(patch_audio before after)
  string(FIND "${code}" "${after}" patched)
  if(NOT patched EQUAL -1)
    return()
  endif()
  string(FIND "${code}" "${before}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "${audio_file} is not the raylib this patch was written for: look at it again")
  endif()
  string(REPLACE "${before}" "${after}" code "${code}")
  set(code "${code}" PARENT_SCOPE)
endfunction()

file(READ "${audio_file}" code)
string(REPLACE "\r\n" "\n" code "${code}")  # (as in PatchRaylibAudioClose.cmake)
set(code_before "${code}")
patch_audio(
"            int sampleSize = ctxFlac->bitsPerSample;
            if (ctxFlac->bitsPerSample == 24) sampleSize = 16;   // Forcing conversion to s16 on UpdateMusicStream()
"
"            int sampleSize = 16;  // (RedGem) what UpdateMusicStream() decodes to
")
patch_audio(
"// Load music stream from file
Music LoadMusicStream(const char *fileName)
"
"#if defined(SUPPORT_FILEFORMAT_FLAC)
// (RedGem) An opened file ready to play as music: closed, and none, when not one frame of it can be
// read, and its frames counted when its header does not say how many there are.
static drflac *ReadyFlacMusic(drflac *flac)
{
    if (flac == NULL) return NULL;

    drflac_uint64 readable = drflac_read_pcm_frames_s16(flac, 1, NULL);
    if (readable == 0)
    {
        drflac_free(flac, NULL);
        return NULL;
    }

    if (flac->totalPCMFrameCount == 0) flac->totalPCMFrameCount = readable + drflac_read_pcm_frames_s16(flac, ~(drflac_uint64)0, NULL);
    drflac__seek_to_first_frame(flac);
    return flac;
}
#endif

// (RedGem) Load music stream from file
Music LoadMusicStream(const char *fileName)
")
patch_audio("drflac *ctxFlac = drflac_open_file(fileName, NULL);"
            "drflac *ctxFlac = ReadyFlacMusic(drflac_open_file(fileName, NULL));")
patch_audio("drflac *ctxFlac = drflac_open_memory((const void*)data, dataSize, NULL);"
            "drflac *ctxFlac = ReadyFlacMusic(drflac_open_memory((const void*)data, dataSize, NULL));")
if(NOT code STREQUAL code_before)
  file(WRITE "${audio_file}" "${code}")
endif()
