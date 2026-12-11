// FASTag::ChunkFlusher (ChunkFlusher.h): chunks reach each stream in the
// order they were handed over, with several streams interleaved and at any
// queue depth; a handed-over chunk comes back empty with a buffer to reuse;
// the destructor writes what is pending; a failed stream stays failed and
// finish() does not throw for it; a write that throws is rethrown by finish()
// and the chunks after it are not written; put() after finish() writes on
// the caller's thread.
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
#include "ChunkFlusher.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>

namespace
{
  void require(bool value, const std::string& message)
  {
    if (!value) throw std::runtime_error(message);
  }

  /// Accepts @p limit bytes, then fails every write.
  class FailingBuf : public std::streambuf
  {
  public:
    explicit FailingBuf(std::size_t limit) : limit_(limit) {}
    std::string text;

  protected:
    std::streamsize xsputn(const char* s, std::streamsize n) override
    {
      if (text.size() + static_cast<std::size_t>(n) > limit_) return 0;
      text.append(s, static_cast<std::size_t>(n));
      return n;
    }
    int_type overflow(int_type c) override
    {
      if (traits_type::eq_int_type(c, traits_type::eof())) return traits_type::not_eof(c);
      const char ch = traits_type::to_char_type(c);
      return xsputn(&ch, 1) == 1 ? c : traits_type::eof();
    }

  private:
    std::size_t limit_;
  };

  std::string chunkText(int stream, int k)
  {
    // sizes vary, so no two chunks are alike and some are large
    return "s" + std::to_string(stream) + "c" + std::to_string(k) + ":" + std::string(static_cast<std::size_t>(k % 97) * 131, 'x') + "\n";
  }
}

int main()
{
  try
  {
    // Order, three streams interleaved, at queue depths 1, 2 and 8.
    for (const std::size_t depth : {std::size_t(1), std::size_t(2), std::size_t(8)})
    {
      std::ostringstream a, b, c;
      std::string ea, eb, ec;
      {
        FASTag::ChunkFlusher f(depth);
        std::string chunk;
        for (int k = 0; k < 3000; ++k)
        {
          std::ostringstream& os = k % 3 == 0 ? a : (k % 5 == 0 ? b : c);
          std::string& e = k % 3 == 0 ? ea : (k % 5 == 0 ? eb : ec);
          const int sid = k % 3 == 0 ? 0 : (k % 5 == 0 ? 1 : 2);
          chunk += chunkText(sid, k);
          e += chunkText(sid, k);
          f.put(os, chunk);
          require(chunk.empty(), "a handed-over chunk is not empty");
        }
        f.finish();
        require(f.busySeconds() >= 0, "busy time");
      }
      require(a.str() == ea && b.str() == eb && c.str() == ec, "order at depth " + std::to_string(depth));
    }

    // A chunk comes back with a buffer to reuse; an empty chunk is no write.
    {
      std::ostringstream os;
      FASTag::ChunkFlusher f;
      std::string chunk(1 << 20, 'y');
      f.put(os, chunk);
      require(chunk.empty() && chunk.capacity() >= (std::size_t(1) << 20), "the next chunk has no buffer");
      f.put(os, chunk);
      f.finish();
      require(os.str() == std::string(1 << 20, 'y'), "an empty chunk was written, or the chunk was lost");
    }

    // The destructor writes what is pending.
    {
      std::ostringstream os;
      {
        FASTag::ChunkFlusher f(1);
        for (int k = 0; k < 50; ++k)
        {
          std::string chunk = chunkText(0, k);
          f.put(os, chunk);
        }
      }
      std::string e;
      for (int k = 0; k < 50; ++k) e += chunkText(0, k);
      require(os.str() == e, "the destructor did not write the pending chunks");
    }

    // A failed write leaves the stream failed (as a direct write would); finish() does not throw.
    {
      FailingBuf buf(10);
      std::ostream os(&buf);
      FASTag::ChunkFlusher f;
      std::string chunk = "0123456789";
      f.put(os, chunk);
      chunk = "more";
      f.put(os, chunk);
      f.finish();
      require(buf.text == "0123456789", "bytes past the failure");
      require(os.fail(), "the stream is not failed");
    }

    // A write that throws: finish() rethrows it; the chunks after it are not written.
    {
      FailingBuf buf(10);
      std::ostream os(&buf);
      os.exceptions(std::ios::badbit | std::ios::failbit);
      std::ostringstream other;
      FASTag::ChunkFlusher f(1);
      std::string chunk = "0123456789";
      f.put(os, chunk);
      chunk = "fails";
      f.put(os, chunk);
      chunk = "never";
      f.put(other, chunk);
      bool thrown = false;
      try
      {
        f.finish();
      }
      catch (...)  // std::ios_base::failure (either libstdc++ ABI)
      {
        thrown = true;
      }
      require(thrown, "finish() did not rethrow the write's exception");
      require(other.str().empty(), "a chunk after the failed write was written");
      f.finish();  // once only
      // After finish(): written on the caller's thread.
      chunk = "later";
      f.put(other, chunk);
      require(other.str() == "later" && chunk.empty(), "put() after finish()");
    }
  }
  catch (const std::exception& e)
  {
    std::cerr << "FAIL: " << e.what() << std::endl;
    return 1;
  }
  std::cout << "chunk_flusher_test: OK" << std::endl;
  return 0;
}
