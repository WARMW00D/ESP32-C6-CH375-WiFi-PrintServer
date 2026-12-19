#pragma once
// Streaming PWG/URF -> PCL 5, PCL XL, PostScript: A4, 300/600 dpi, simplex or duplex.
// Format reference: PWG 5102.4-2012, sections 4.2-4.4.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "PrintLanguage.h"

#ifndef MOBILE_PRINT_COLOR_DELTA
#define MOBILE_PRINT_COLOR_DELTA 1
#endif

namespace mobileprint {
inline uint32_t be32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | p[3];
}

// PCL compression method 2 (TIFF PackBits). Control byte 0..127 means
// 1..128 literal bytes follow; 129..255 means repeat the next byte
// 257-control times (2..128). Output never exceeds n + ceil(n / 128).
inline size_t packBits(const uint8_t *in, size_t n, uint8_t *out) {
  size_t i = 0, o = 0;
  while (i < n) {
    size_t run = 1;
    while (i + run < n && run < 128 && in[i + run] == in[i]) ++run;
    if (run >= 2) {
      out[o++] = uint8_t(257 - run);
      out[o++] = in[i];
      i += run;
      continue;
    }
    // Literal block: stop before a run of three equal bytes (cheaper as a run).
    const size_t start = i;
    size_t len = 0;
    while (i < n && len < 128) {
      if (i + 2 < n && in[i] == in[i + 1] && in[i] == in[i + 2]) break;
      ++i; ++len;
    }
    out[o++] = uint8_t(len - 1);
    memcpy(out + o, in + start, len);
    o += len;
  }
  return o;
}

// PCL method 3: replace up to 8 bytes relative to the preceding row.
// Return capacity+1 if the delta does not fit the caller's budget.
inline size_t deltaRow(const uint8_t *in, const uint8_t *seed, size_t n,
                       uint8_t *out, size_t capacity) {
  size_t pos = 0, o = 0;
  while (pos < n) {
    size_t start = pos;
    while (start < n && in[start] == seed[start]) ++start;
    if (start == n) break;
    size_t count = 1;
    while (count < 8 && start + count < n &&
           in[start + count] != seed[start + count]) ++count;
    size_t offset = start - pos;
    size_t ext = offset >= 31 ? 1 + (offset - 31) / 255 : 0;
    if (1 + ext + count > capacity - o) return capacity + 1;
    out[o++] = uint8_t(((count - 1) << 5) | (offset < 31 ? offset : 31));
    if (offset >= 31) {
      offset -= 31;
      while (offset >= 255) { out[o++] = 255; offset -= 255; }
      out[o++] = uint8_t(offset);
    }
    memcpy(out + o, in + start, count);
    o += count; pos = start + count;
  }
  // An explicit one-byte replacement also represents an identical row.
  // Avoid relying on printer-specific zero-length transfer behavior.
  if (!o && n) {
    if (capacity < 2) return capacity + 1;
    out[o++] = 0; out[o++] = in[0];
  }
  return o;
}

class PwgRaster {
 public:
  typedef bool (*Writer)(const uint8_t *, size_t);
  explicit PwgRaster(Writer writer) : writer_(writer) { reset(); }
  void reset() {
    state_ = Sync; pos_ = rowPos_ = row_ = pages_ = repeat_ = run_ = 0;
    urf_ = false; expectedPages_ = 0; pixelPos_ = 0; colorPage_ = false;
    started_ = pageOpen_ = false; error_ = nullptr;
    outLen_ = 0; blankRows_ = 0; inputBytes_ = pclBytes_ = 0; mode2Rows_ = mode3Rows_ = 0; psTupleN_=0; psTuple_=0; psColumn_=0;
  }
  const char *error() const { return error_; }
  bool usbError() const { return error_ && strcmp(error_, "USB write failed") == 0; }
  bool pending() const { return state_ == Emit; }
  uint32_t pages() const { return pages_; }
  bool started() const { return started_; }
  uint64_t inputBytes() const { return inputBytes_; }
  uint64_t pclBytes() const { return pclBytes_; }
  uint32_t mode2Rows() const { return mode2Rows_; }
  uint32_t mode3Rows() const { return mode3Rows_; }
  void setDuplex(const char *sides) {
    duplex_ = sides && strcmp(sides, "two-sided-long-edge") == 0 ? 1 :
              sides && strcmp(sides, "two-sided-short-edge") == 0 ? 2 : 0;
  }

  void setLanguage(OutputLanguage language, bool pjl=true) { language_=language; usePjl_=pjl; }
  OutputLanguage language() const { return language_; }
  void setColor(bool enable) { allowColor_ = enable; }
  void setFormat(bool urf) { format_ = urf ? 1 : 0; }

  // Caller must drain pending rows before feeding more input. Never retain a page.
  bool feed(uint8_t byte) {
    if (error_) return false;
    ++inputBytes_;
    switch (state_) {
      case Sync:
        if (!pos_) urf_ = byte == 'U';
        if ((format_ == 1) != urf_) return fail("Raster format does not match IPP document-format");
        if (pos_ < (urf_ ? 8u : 4u) && byte != uint8_t((urf_ ? "UNIRAST" : "RaS2")[pos_]))
          return fail("Invalid raster signature");
        if (++pos_ == (urf_ ? 8u : 4u)) { pos_ = 0; state_ = urf_ ? FileCount : Header; }
        break;
      case FileCount:
        header_[pos_++] = byte;
        if (pos_ == 4) {
          expectedPages_ = be32(header_);
          if (expectedPages_ > 1000 && expectedPages_ != UINT32_MAX) return fail("Too many declared pages");
          pos_ = 0; state_ = Header;
        }
        break;
      case Header:
        header_[pos_++] = byte;
        if (pos_ == (urf_ ? 32u : sizeof(header_))) {
          pos_ = 0; blankRows_ = 0;
          if (!openPage()) return false;
          row_ = 0; state_ = Repeat;
        }
        break;
      case Repeat:
        repeat_ = uint16_t(byte) + 1;
        if (repeat_ > height_ - row_) return fail("Row repeat exceeds page");
        rowPos_ = 0; state_ = Control;
        break;
      case Control:
        // PWG: 0..127 repeat count+1, 129..255 literal count 257-control.
        // 128 is not a valid PWG run (unlike extensions in some CUPS readers).
        if (byte == 128) {
          if (!urf_) return fail("Invalid PWG run");
          memset(rowData_ + rowPos_, 255, bytesPerLine_ - rowPos_);
          rowPos_ = bytesPerLine_; state_ = Emit; break;
        }
        literal_ = byte > 128;
        run_ = literal_ ? 257 - byte : byte + 1;
        if (size_t(run_) * pixelBytes_ > bytesPerLine_ - rowPos_) return fail("Run exceeds row");
        pixelPos_ = 0; state_ = Value;
        break;
      case Value:
        if (literal_) {
          rowData_[rowPos_++] = byte;
          if (++pixelPos_ == pixelBytes_) { pixelPos_ = 0; --run_; }
        } else {
          pixel_[pixelPos_++] = byte;
          if (pixelPos_ == pixelBytes_) {
            for (; run_; --run_) { memcpy(rowData_ + rowPos_, pixel_, pixelBytes_); rowPos_ += pixelBytes_; }
          }
        }
        if (!run_) state_ = rowPos_ == bytesPerLine_ ? Emit : Control;
        break;
      case Emit: return fail("Decoder must drain before input");
    }
    return true;
  }

  // One physical row per call; the caller decides how many rows to drain
  // per loop() pass. Output is buffered, so a row rarely costs a USB write.
  bool drain() {
    if (error_) return false;
    if (state_ != Emit) return true;
    if (row_ >= margin_ && row_ < height_ - margin_) {
      const uint32_t outWidth = width_ - 2 * margin_;
      if (colorPage_ && language_ != OutputLanguage::Pcl5) {
        const uint8_t *rgb=rowData_+3*margin_;
        if (!otherRow(rgb,outWidth*3)) return false;
      } else if (colorPage_) {
        // RGB raster rows must be sent in full; zero padding would be black.
        const uint8_t *rgb = rowData_ + 3 * margin_;
        size_t count = outWidth * 3;
        size_t nPacked = 0;
        uint8_t mode = 2;
#if MOBILE_PRINT_COLOR_DELTA
        if (seedValid_ && memcmp(rgb, seed_, count)==0) {
          packed_[0]=0; packed_[1]=rgb[0]; nPacked=2; mode=3;
        } else {
          nPacked = packBits(rgb, count, packed_);
        if (seedValid_) {
          // A mode switch takes five bytes. Only choose delta if it wins.
          const size_t budget = nPacked > (colorMode_ == 2 ? 5u : 0u)
              ? nPacked - (colorMode_ == 2 ? 5u : 0u) : 0;
          const size_t delta = deltaRow(rgb, seed_, count, packed_, budget);
          if (delta <= budget && (delta < nPacked || colorMode_ == 3)) {
            nPacked = delta; mode = 3;
          } else {
            nPacked = packBits(rgb, count, packed_);
          }
        }
        }
        if (mode != colorMode_) {
          if (!text(mode == 3 ? "\033*b3M" : "\033*b2M")) return false;
          colorMode_ = mode;
        }
        memcpy(seed_, rgb, count);
        seedValid_ = true;
#else
        nPacked = packBits(rgb, count, packed_);
#endif
        if (mode == 3) ++mode3Rows_; else ++mode2Rows_;
        char cmd[32];
        int n = snprintf(cmd, sizeof(cmd), "\033*b%uW", unsigned(nPacked));
        if (!write(reinterpret_cast<const uint8_t *>(cmd), size_t(n)) || !write(packed_, nPacked)) return false;
      } else {
      const size_t count = (outWidth + 7) / 8;
      memset(bits_, 0, count);
      static const uint8_t bayer[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}
      };
      for (uint32_t x = 0; x < outWidth; ++x) {
        const uint32_t src = x + margin_;
        bool black;
        if (depth_ == 1) {
          bool bit = (rowData_[src / 8] & (0x80 >> (src & 7))) != 0;
          black = colorSpace_ == 3 ? bit : !bit; // DeviceK vs sGray
        } else {
          uint8_t gray = rowData_[src];
          black = gray < uint8_t(bayer[row_ & 3][src & 3] * 16 + 8);
        }
        if (black) bits_[x / 8] |= 0x80 >> (x & 7);
      }
      if (language_ != OutputLanguage::Pcl5) {
        // Both PS DeviceGray and the XL indexed palette use 0=black, 1=white.
        for(size_t i=0;i<count;++i) bits_[i]^=255;
        if(!otherRow(bits_,count)) return false;
      } else {
      // PCL zero-fills the rest of a short row, so trailing white bytes are
      // dropped. Fully white rows are not sent at all: they are counted and
      // skipped with one Raster Y Offset before the next non-white row.
      size_t used = count;
      while (used && !bits_[used - 1]) --used;
      if (!used) ++blankRows_;
      else {
        char command[32];
        if (blankRows_) {
          int n = snprintf(command, sizeof(command), "\033*b%uY", unsigned(blankRows_));
          if (!write(reinterpret_cast<const uint8_t *>(command), size_t(n))) return false;
          blankRows_ = 0;
        }
        const size_t packed = packBits(bits_, used, packed_);
        int n = snprintf(command, sizeof(command), "\033*b%uW", unsigned(packed));
        if (!write(reinterpret_cast<const uint8_t *>(command), size_t(n)) ||
            !write(packed_, packed)) return false;
      }
      }
      }
    }
    ++row_;
    if (--repeat_) return true;
    if (row_ == height_) {
      blankRows_ = 0; // trailing white rows never need to be printed
      if (language_ == OutputLanguage::Pcl5) { if (!text("\033*rB\f")) return false; }
      else if (language_ == OutputLanguage::PclXL) {
        if(!xlOp(0xb2) || !xlU16(1,0x31) || !xlOp(0x44)) return false;
      } else if (!psEndRaster() || !text("grestore\nshowpage\n")) return false;
      pageOpen_ = false; ++pages_; state_ = Header;
    } else state_ = Repeat;
    return true;
  }

  bool finish() {
    if (error_) return false;
    if (!pages_ || state_ != Header || pos_ || (urf_ && expectedPages_ && expectedPages_ != UINT32_MAX && pages_ != expectedPages_)) return fail("Truncated or incomplete raster document");
    // Close the PCL language and the PJL job explicitly.  Some LaserJet
    // firmware keeps the USB status LED blinking until it sees EOJ/UEL.
    if(language_==OutputLanguage::Pcl5 && !text("\033E"))return false;
    if(language_==OutputLanguage::PclXL && (!xlOp(0x49)||!xlOp(0x42)))return false;
    if(language_==OutputLanguage::PostScript) {
      char trailer[64];int n=snprintf(trailer,sizeof(trailer),"%%%%Trailer\n%%%%Pages: %u\n%%%%EOF\n",unsigned(pages_));
      if(n<=0||size_t(n)>=sizeof(trailer)||!text(trailer))return false;
    }
    return closeLanguage() && flushOut();
  }
  void abort() {
    // A partial page may already have printed. Never resend failed USB bytes:
    // flushOut() drops its buffer before calling the writer. Buffered rows
    // that were never attempted are sent first so the PCL stream stays whole.
    if (started_) {
      if(language_==OutputLanguage::Pcl5) text("\033*rB\033E");
      else if(language_==OutputLanguage::PclXL) {
        // Do not synthesize the missing image data or finish a partial page.
        // On PJL devices UEL aborts the language; otherwise close the USB job.
      } else if(language_==OutputLanguage::PostScript && !usbError()) {
        if(pageOpen_) { psEndRaster(); text("grestore\n"); }
        text("%%EOF\n");
      }
      closeLanguage();
      flushOut();
    }
    reset();
  }

 private:
  enum State { Sync, FileCount, Header, Repeat, Control, Value, Emit } state_;
  Writer writer_;
  uint8_t header_[1796], rowData_[4961 * 3], bits_[621];
  uint8_t packed_[4961 * 3 + (4961 * 3) / 128 + 1]; // worst case RGB PackBits
  #if MOBILE_PRINT_COLOR_DELTA
  uint8_t seed_[4961 * 3];
  uint8_t colorMode_ = 2;
  bool seedValid_ = false;
#endif
  uint64_t inputBytes_ = 0, pclBytes_ = 0;
  uint32_t mode2Rows_ = 0, mode3Rows_ = 0;
  uint8_t pixel_[3], pixelBytes_ = 1, pixelPos_ = 0;
  bool urf_ = false, allowColor_ = false, colorPage_ = false, previousColor_ = false;
  uint8_t format_ = 0; uint32_t expectedPages_ = 0;
  uint8_t out_[1024];                   // USB output buffer (16 packets of 64)
  size_t outLen_ = 0;
  uint32_t blankRows_ = 0;
  uint32_t dpi_ = 300, margin_ = 75; // 6.35 mm: dpi / 4
  uint32_t width_ = 0, height_ = 0, depth_ = 0, colorSpace_ = 0;
  uint32_t bytesPerLine_ = 0, row_, pages_;
  size_t pos_, rowPos_;
  uint16_t repeat_, run_;
  bool literal_ = false, started_, pageOpen_;
  uint8_t duplex_ = 0;
  const char *error_;
  bool fail(const char *s) { error_ = s; return false; }
  // Small PCL commands and row data are collected into out_ and sent in
  // 1 KB blocks instead of one short USB transfer per command.
  bool write(const uint8_t *p, size_t n) {
    while (n) {
      if (outLen_ == sizeof(out_) && !flushOut()) return false;
      size_t take = sizeof(out_) - outLen_;
      if (take > n) take = n;
      memcpy(out_ + outLen_, p, take);
      outLen_ += take; p += take; n -= take;
    }
    return true;
  }
  bool flushOut() {
    if (!outLen_) return true;
    const size_t n = outLen_;
    outLen_ = 0;
    if (!writer_(out_, n)) return fail("USB write failed");
    pclBytes_ += n;
    return true;
  }
  bool text(const char *s) { return write(reinterpret_cast<const uint8_t *>(s), strlen(s)); }
  OutputLanguage language_=OutputLanguage::Pcl5;
  bool usePjl_=true;
  uint32_t psTuple_=0;
  uint8_t psTupleN_=0, psColumn_=0;
  bool xlOp(uint8_t v) { return write(&v,1); }
  bool xlU8(uint8_t v,uint8_t attr) {
    const uint8_t b[]={0xc0,v,0xf8,attr};return write(b,sizeof(b));
  }
  bool xlU16(uint16_t v,uint8_t attr) {
    const uint8_t b[]={0xc1,uint8_t(v),uint8_t(v>>8),0xf8,attr};return write(b,sizeof(b));
  }
  bool xlXY(uint16_t x,uint16_t y,uint8_t attr) {
    const uint8_t b[]={0xd1,uint8_t(x),uint8_t(x>>8),uint8_t(y),uint8_t(y>>8),0xf8,attr};return write(b,sizeof(b));
  }
  bool xlData(size_t n) {
    const uint8_t b[]={0xfa,uint8_t(n),uint8_t(n>>8),uint8_t(n>>16),uint8_t(n>>24)};
    return write(b,sizeof(b));
  }
  bool closeLanguage() {
    return !usePjl_ || text("\033%-12345X@PJL EOJ NAME=\"IPP\"\r\n\033%-12345X");
  }
  bool startOtherJob() {
    if(usePjl_) {
      if(!text("\033%-12345X@PJL JOB NAME=\"IPP\"\r\n"))return false;
      // XL/PS also carry their own page duplex controls.
      if(language_==OutputLanguage::PclXL) {
        if(!text(colorPage_?"@PJL SET RENDERMODE=COLOR\r\n":"@PJL SET RENDERMODE=GRAYSCALE\r\n"))return false;
        if(!text(dpi_==600?"@PJL SET RESOLUTION=600\r\n":"@PJL SET RESOLUTION=300\r\n"))return false;
      }
      if(!text(language_==OutputLanguage::PclXL?"@PJL ENTER LANGUAGE=PCLXL\r\n":"@PJL ENTER LANGUAGE=POSTSCRIPT\r\n")) return false;
    }
    started_=true;
    if(language_==OutputLanguage::PclXL) {
      // Little endian protocol class 1.1. UnitsPerMeasure, Measure, ErrorReport,
      // BeginSession, SourceType, DataOrg, OpenDataSource.
      return text(") HP-PCL XL;1;1;Comment ESP32 IPP\n") &&
        xlXY(dpi_,dpi_,0x89)&&xlU8(0,0x86)&&xlU8(3,0x8f)&&xlOp(0x41)&&
        xlU8(0,0x88)&&xlU8(1,0x82)&&xlOp(0x48);
    }
    if(!text("%!PS-Adobe-3.0\n%%Pages: (atend)\n%%LanguageLevel: 2\n%%EndComments\n"
             "<< /PageSize [595.2756 841.8898] >> setpagedevice\n"
             "currentpagedevice /Duplex known { "))return false;
    if(!text(duplex_? "<< /Duplex true >> setpagedevice ":"<< /Duplex false >> setpagedevice "))return false;
    if(duplex_ && !text(duplex_==2?"currentpagedevice /Tumble known { << /Tumble true >> setpagedevice } if ":"currentpagedevice /Tumble known { << /Tumble false >> setpagedevice } if "))return false;
    return text("} if\n");
  }
  bool openOtherPage() {
    // XL uses job/session units; reject a mixed-resolution XL job rather than
    // drawing subsequent pages at an incorrect scale.
    if(started_ && language_==OutputLanguage::PclXL && dpi_!=sessionDpi_)return fail("Mixed PCL XL resolutions unsupported");
    if(!started_) { sessionDpi_=dpi_; if(!startOtherJob())return false; }
    uint16_t w=width_-2*margin_,h=height_-2*margin_;
    pageOpen_=true;
    if(language_==OutputLanguage::PclXL) {
      // BeginPage (portrait, A4, auto source, simplex or explicit duplex side).
      if(!xlU8(0,0x28)||!xlU8(2,0x25)||!xlU8(1,0x26))return false;
      if(duplex_) {
        if(!xlU8(duplex_==1?1:0,0x35)||!xlU8(pages_&1,0x36))return false;
      }else if(!xlU8(0,0x34))return false;
      if(!xlOp(0x43)||!xlU8(0xcc,0x2c)||!xlOp(0x7b))return false;
      // DeviceRGB direct pixels, or DeviceGray indexed palette [black,white].
      if(!xlU8(colorPage_?2:1,0x03))return false;
      if(!colorPage_) {
        const uint8_t palette[]={0xc0,2,0xf8,0x02,0xc8,0xc0,2,0,255,0xf8,0x06};
        if(!write(palette,sizeof(palette)))return false;
      }
      if(!xlOp(0x6a)||!xlXY(margin_,margin_,0x4c)||!xlOp(0x6b))return false;
      // ColorDepth, ColorMapping, SourceWidth, SourceHeight, DestinationSize.
      return xlU8(colorPage_?2:0,0x62)&&xlU8(colorPage_?0:1,0x64)&&
        xlU16(w,0x6c)&&xlU16(h,0x6b)&&xlXY(w,h,0x67)&&xlOp(0xb0);
    }
    psTuple_=0;psTupleN_=0;psColumn_=0;
    char cmd[650];
    int n=snprintf(cmd,sizeof(cmd),
      "%%%%Page: %u %u\n"
      "gsave 18 18 translate %u 72 mul %u div %u 72 mul %u div scale\n"
      "/%s setcolorspace\n/A85 currentfile /ASCII85Decode filter def\n/Rsrc A85 /RunLengthDecode filter def\n"
      "<< /ImageType 1 /Width %u /Height %u /BitsPerComponent %u /Decode [%s] "
      "/ImageMatrix [%u 0 0 -%u 0 %u] /DataSource Rsrc >> image\n",
      unsigned(pages_+1),unsigned(pages_+1),
      unsigned(w),unsigned(dpi_),unsigned(h),unsigned(dpi_),colorPage_?"DeviceRGB":"DeviceGray",
      unsigned(w),unsigned(h),colorPage_?8u:1u,colorPage_?"0 1 0 1 0 1":"0 1",
      unsigned(w),unsigned(h),unsigned(h));
    return n>0 && size_t(n)<sizeof(cmd) && write(reinterpret_cast<const uint8_t*>(cmd),size_t(n));
  }
  uint32_t sessionDpi_=0;
  bool psAscii85Group(uint32_t value,unsigned n) {
    char out[5];
    if(n==4 && value==0) {out[0]='z';n=0;}
    else for(int i=4;i>=0;--i){out[i]=char(value%85+33);value/=85;}
    unsigned length=n?n+1:1;
    if(!write(reinterpret_cast<const uint8_t*>(out),length))return false;
    psColumn_+=length;
    if(psColumn_>=75){psColumn_=0;return text("\n");}
    return true;
  }
  bool psAscii85(const uint8_t *p,size_t n) {
    for(size_t i=0;i<n;++i){
      psTuple_=(psTuple_<<8)|p[i];
      if(++psTupleN_==4){if(!psAscii85Group(psTuple_,4))return false;psTuple_=0;psTupleN_=0;}
    }
    return true;
  }
  bool psEndRaster() {
    const uint8_t eod=128;
    if(!psAscii85(&eod,1))return false;
    if(psTupleN_ && !psAscii85Group(psTuple_<<(8*(4-psTupleN_)),psTupleN_))return false;
    psTupleN_=0;psTuple_=0;
    return text("~>\nRsrc flushfile Rsrc closefile A85 flushfile A85 closefile\n");
  }
  bool otherRow(const uint8_t* p,size_t n) {
    // RunLengthEncode / TIFF PackBits. XL rows have 4-byte alignment;
    // encode the padding as a separate literal run, or send uncompressed
    // if RLE is larger. Each ReadImage is one complete row.
    size_t packed=packBits(p,n,packed_);
    if(language_==OutputLanguage::PostScript)return psAscii85(packed_,packed);
    size_t pad=(4-n%4)%4;
    const uint8_t zeros[]={0,0,0};
    uint16_t line=row_-margin_;
    size_t compressed=packed+(pad?pad+1:0);
    bool rle=compressed<n+pad;
    if(!xlU16(line,0x6d)||!xlU16(1,0x63)||!xlU8(rle?1:0,0x65)||!xlOp(0xb1)||!xlData(rle?compressed:n+pad))return false;
    if(rle) {
      if(!write(packed_,packed))return false;
      if(pad) {uint8_t control=uint8_t(pad-1);if(!write(&control,1)||!write(zeros,pad))return false;}
      return true;
    }
    return write(p,n)&&write(zeros,pad);
  }
  bool openPage() {
    if (urf_) {
      width_ = be32(header_ + 12); height_ = be32(header_ + 16);
      depth_ = header_[0] == 24 ? 8 : header_[0];
      colorPage_ = header_[0] == 24 && header_[1] == 1;
      if (!colorPage_ && !(header_[0] == 8 && header_[1] == 0)) return fail("Unsupported URF color space");
      colorSpace_ = colorPage_ ? 19 : 18; pixelBytes_ = colorPage_ ? 3 : 1;
      dpi_ = be32(header_ + 20); bytesPerLine_ = width_ * pixelBytes_;
      if (expectedPages_ && expectedPages_ != UINT32_MAX && pages_ >= expectedPages_) return fail("Unexpected extra page");
    } else {
    width_ = be32(header_ + 372); height_ = be32(header_ + 376);
    depth_ = be32(header_ + 384); colorSpace_ = be32(header_ + 400);
    bytesPerLine_ = be32(header_ + 392);
    dpi_ = be32(header_ + 276);
    colorPage_ = depth_ == 8 && colorSpace_ == 19;
    pixelBytes_ = colorPage_ ? 3 : 1;
    }
    margin_ = dpi_ / 4;
    const bool geometry = dpi_ == 300
      ? width_ >= 2480 && width_ <= 2481 && height_ >= 3507 && height_ <= 3508
      : dpi_ == 600 && width_ >= 4960 && width_ <= 4961 && height_ >= 7015 && height_ <= 7016;
    if (!geometry || (!urf_ && be32(header_ + 280) != dpi_) || bytesPerLine_ > sizeof(rowData_))
      return fail("Only full-page A4 at 300 or 600 dpi is supported");
    // CUPS/PWG sets Duplex at +272 and Tumble at +368 for two-sided jobs.
    // They are boolean fields; accept either value and let the IPP sides
    // attribute select the PCL binding direction.
    if (!urf_ && (be32(header_ + 272) > 1 || be32(header_ + 368) > 1 || be32(header_ + 340) > 1 ||
        be32(header_ + 344) || be32(header_ + 456) > 1 || be32(header_ + 460) > 1 ||
        be32(header_ + 396) || be32(header_ + 420) != (colorPage_ ? 3u : 1u) ||
        be32(header_ + 388) != depth_ * pixelBytes_ ||
        !((depth_ == 1 && (colorSpace_ == 3 || colorSpace_ == 18)) ||
          (depth_ == 8 && (colorSpace_ == 18 || colorPage_))) ||
        bytesPerLine_ != (width_ * depth_ * pixelBytes_ + 7) / 8))
      return fail("Unsupported PWG page settings");
    if (colorPage_ && !allowColor_) return fail("Color raster not enabled for this printer");
    // Prevent interpreting RGB bytes as mono if a client changes pixel format mid-job.
    if (pages_ && previousColor_ != colorPage_) return fail("Mixed RGB/mono pages unsupported");
    previousColor_ = colorPage_;
    if (pages_ >= 1000) return fail("Too many pages");
    if(language_==OutputLanguage::None) return fail("No supported printer language selected");
    if(language_!=OutputLanguage::Pcl5) return openOtherPage();
    if (!started_) {
      // HP P2015 supports PCL 5. No PDF/PostScript interpreter on the ESP32.
      const char *pjlDuplex = duplex_ == 1
        ? "@PJL SET DUPLEX=ON\n@PJL SET BINDING=LONGEDGE\n"
        : duplex_ == 2
          ? "@PJL SET DUPLEX=ON\n@PJL SET BINDING=SHORTEDGE\n"
          : "@PJL SET DUPLEX=OFF\n";
      char start[220];
      int startLen = snprintf(start, sizeof(start),
        "\033%%-12345X@PJL JOB NAME=\"IPP\"\n%s@PJL ENTER LANGUAGE=PCL\n\033E", pjlDuplex);
      if(usePjl_) {
        if (startLen <= 0 || size_t(startLen)>=sizeof(start) || !write(reinterpret_cast<const uint8_t *>(start), size_t(startLen))) return false;
      } else if(!text("\033E")) return false;
      started_ = true;
    }
    char command[180];
    // Duplex is a job-level setting. Repeating it before page 2 can make
    // older LaserJet firmware start a new physical sheet instead of using
    // the back side of the current one.
    const char *duplexCommand = pages_ ? "" :
      (duplex_ == 1 ? "\033&l1S" : duplex_ == 2 ? "\033&l2S" : "\033&l0S");
    const char *jobPageSetup = pages_ ? "" : "\033&l26A\033&l0O\033&l0E\033&l0L\033&l1X";
    // PCL logical left edge is 1/4 inch from physical paper; crop that margin.
    // Top margin zero, then move down 1/4 inch in the selected device units.
    int n = snprintf(command, sizeof(command),
      "%s%s"
      "\033&a0L\033&u%uD\033*p0X\033*p%uY\033*t%uR\033*r%uS\033*r%uT"
      , jobPageSetup, duplexCommand,
      unsigned(dpi_), unsigned(margin_), unsigned(dpi_),
      unsigned(width_ - 2 * margin_), unsigned(height_ - 2 * margin_));
    pageOpen_ = true;
    if (!write(reinterpret_cast<const uint8_t *>(command), size_t(n))) return false;
    if (colorPage_) {
      const uint8_t cid[] = {27, '*', 'v', '6', 'W', 0, 3, 0, 8, 8, 8};
      if (!write(cid, sizeof(cid))) return false;
    }
    #if MOBILE_PRINT_COLOR_DELTA
    seedValid_ = false; colorMode_ = 2;
#endif
    return text("\033*r1A\033*b2M");
  }
};
} // namespace mobileprint
