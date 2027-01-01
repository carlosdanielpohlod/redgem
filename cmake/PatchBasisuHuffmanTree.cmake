# Script mode, run in Basis Universal's sources once they are fetched (everywhere): a Huffman
# decoding table whose single used symbol has a code longer than the fast lookup is an incomplete
# prefix code, which huffman_decoding_table::init() allows, and its tree's last pair of slots can
# then hold only that symbol, in the pair's first slot. decode_huffman() reads the second slot
# when a picture's bits take that side, past the end of the tree: a made-up ETC1S KTX2 picture
# whose selector-history model is such a table reads heap memory it does not own (the nightly
# fuzzer found it on 2026-12-29, and again every night after). Padding the tree to a whole pair
# leaves that slot reading 0, as the empty slots of every earlier pair already do. Running it
# twice changes nothing.
#   cmake -P PatchBasisuHuffmanTree.cmake      (in Basis Universal's source folder)
set(transcoder_file "transcoder/basisu_transcoder_internal.h")
set(unpadded_tree
"				m_tree[idx] = (int16_t)sym_index;
			}

			return true;
")
set(padded_tree
"				m_tree[idx] = (int16_t)sym_index;
			}

			// (RedGem) The tree's last pair of slots whole, empty slot included: see
			// cmake/PatchBasisuHuffmanTree.cmake in RedGem.
			if (m_tree.size() & 1)
				m_tree.resize(m_tree.size() + 1);

			return true;
")

file(READ "${transcoder_file}" code)
# (Basis Universal has no .gitattributes: a Windows checkout may end its lines with CR LF.
# Matched, and written, with LF alone, which every compiler reads the same.)
string(REPLACE "\r\n" "\n" code "${code}")
string(FIND "${code}" "${padded_tree}" patched)
if(patched EQUAL -1)
  string(FIND "${code}" "${unpadded_tree}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "${transcoder_file} is not the Basis Universal this patch was written for: look at it again")
  endif()
  string(REPLACE "${unpadded_tree}" "${padded_tree}" code "${code}")
  file(WRITE "${transcoder_file}" "${code}")
endif()
