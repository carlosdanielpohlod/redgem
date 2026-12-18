# Script mode, run in raylib's sources once they are fetched (everywhere): a FLAC file played as
# music is a stream of 16-bit samples, whatever the file holds. raylib always decodes it to 16 bits
# but took the stream's sample size from the file (24 bits aside), so an 8-bit or 12-bit file was
# decoded past the end of its buffer, and a 20-bit or 32-bit one played as noise. Running it twice
# changes nothing.
#   cmake -P PatchRaylibFlacMusic.cmake      (in raylib's source folder)
set(audio_file "src/raudio.c")
set(file_size
"            int sampleSize = ctxFlac->bitsPerSample;
            if (ctxFlac->bitsPerSample == 24) sampleSize = 16;   // Forcing conversion to s16 on UpdateMusicStream()
")
set(decoded_size
"            int sampleSize = 16;  // (RedGem) what UpdateMusicStream() decodes to
")

file(READ "${audio_file}" code)
string(REPLACE "\r\n" "\n" code "${code}")  # (as in PatchRaylibAudioClose.cmake)
string(FIND "${code}" "${decoded_size}" patched)
if(patched EQUAL -1)
  string(FIND "${code}" "${file_size}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "${audio_file} is not the raylib this patch was written for: look at it again")
  endif()
  string(REPLACE "${file_size}" "${decoded_size}" code "${code}")
  file(WRITE "${audio_file}" "${code}")
endif()
