#ifndef PSP_WIN32API_H
#define PSP_WIN32API_H

/*
 * Lightweight Win32API / MiniFFI compatibility shim for PSP builds.
 *
 * RPG Maker XP / VX / VX Ace scripts frequently instantiate Win32API at
 * load time (e.g. kernel32 RtlZeroMemory, MultiByteToWideChar,
 * WideCharToMultiByte, GetPrivateProfileStringA, user32 MessageBoxA,
 * GetAsyncKeyState, GetSystemMetrics, etc.). Since PSP has no Windows
 * DLLs or libffi support, this shim provides pure-Ruby implementations
 * of the common calls and safe default fallbacks for everything else.
 */

static const char *psp_win32api_rb = R"RUBY(
class Win32API
  CP_UTF8 = 65001
  CP_UTF7 = 65000

  def initialize(dll, func, import = nil, export = '0')
    @dll = dll.to_s
    @func = func.to_s
    @import = import
    @export = export.is_a?(Array) ? export.first.to_s : export.to_s
    yield self if block_given?
  end

  def call(*args)
    case @func
    when 'RtlZeroMemory'
      buf, len = args[0], args[1].to_i
      if buf.is_a?(String) && len > 0
        n = len < buf.bytesize ? len : buf.bytesize
        enc = buf.encoding
        buf.force_encoding(Encoding::BINARY)
        buf[0, n] = ("\x00" * n).b
        buf.force_encoding(enc) if buf.dup.force_encoding(enc).valid_encoding?
      end
      0

    when 'RtlMoveMemory'
      dst, src, len = args[0], args[1], args[2].to_i
      if dst.is_a?(String) && src.is_a?(String) && len > 0
        n = [len, dst.bytesize, src.bytesize].min
        _write_bytes(dst, src.b.byteslice(0, n))
      end
      0

    when 'MultiByteToWideChar'
      cp, _flags, src, src_len, dst, dst_chars = args
      return 0 unless src.is_a?(String)
      raw = src.b
      include_nul = false
      if src_len.nil? || src_len.to_i < 0
        nul_idx = raw.index("\x00".b)
        raw = nul_idx ? raw.byteslice(0, nul_idx) : raw
        include_nul = true
      else
        raw = raw.byteslice(0, src_len.to_i) || "".b
      end
      utf8 = _decode_mb(raw, cp.to_i)
      wide = utf8.encode(Encoding::UTF_16LE, invalid: :replace, undef: :replace).b
      wide << "\x00\x00".b if include_nul
      units = wide.bytesize / 2
      return units if dst.nil? || dst == 0 || dst_chars.to_i <= 0
      max_units = dst_chars.to_i
      write_units = units < max_units ? units : max_units
      _write_bytes(dst, wide.byteslice(0, write_units * 2))
      write_units

    when 'WideCharToMultiByte'
      cp, _flags, src, src_chars, dst, dst_bytes = args
      return 0 unless src.is_a?(String)
      raw = src.b
      include_nul = false
      if src_chars.nil? || src_chars.to_i < 0
        # Find UTF-16LE NUL terminator on 2-byte boundary
        i = 0
        limit = raw.bytesize - (raw.bytesize % 2)
        while i < limit
          break if raw.getbyte(i) == 0 && raw.getbyte(i + 1) == 0
          i += 2
        end
        raw = raw.byteslice(0, i) || "".b
        include_nul = true
      else
        raw = raw.byteslice(0, src_chars.to_i * 2) || "".b
      end
      raw = raw.byteslice(0, raw.bytesize - (raw.bytesize % 2)) || "".b
      utf8 = raw.dup.force_encoding(Encoding::UTF_16LE)
                .encode(Encoding::UTF_8, invalid: :replace, undef: :replace)
      out = _encode_mb(utf8, cp.to_i).b
      out << "\x00".b if include_nul
      return out.bytesize if dst.nil? || dst == 0 || dst_bytes.to_i <= 0
      max_bytes = dst_bytes.to_i
      write_len = out.bytesize < max_bytes ? out.bytesize : max_bytes
      _write_bytes(dst, out.byteslice(0, write_len))
      write_len

    when 'GetPrivateProfileString', 'GetPrivateProfileStringA', 'GetPrivateProfileStringW'
      section, key, default_val, dst, size, filename = args
      val = _read_ini(filename, section, key, default_val)
      return 0 unless dst.is_a?(String)
      max_len = [size.to_i - 1, dst.bytesize - 1, 0].max
      out = val.b.byteslice(0, max_len) || "".b
      _write_bytes(dst, out + "\x00".b)
      out.bytesize

    when 'GetPrivateProfileInt', 'GetPrivateProfileIntA', 'GetPrivateProfileIntW'
      section, key, default_val, filename = args
      val = _read_ini(filename, section, key, default_val.to_s)
      val.to_i

    when 'WritePrivateProfileString', 'WritePrivateProfileStringA', 'WritePrivateProfileStringW'
      1

    when 'MessageBox', 'MessageBoxA', 'MessageBoxW'
      text = args[1].to_s
      caption = args[2].to_s
      puts "[Win32API MessageBox] #{caption}: #{text}"
      1

    when 'GetTickCount', 'timeGetTime'
      (Time.now.to_f * 1000.0).to_i & 0x7FFFFFFF

    when 'GetSystemMetrics'
      case args[0].to_i
      when 0 then 480
      when 1 then 272
      else 0
      end

    when 'FindWindow', 'FindWindowA', 'FindWindowW', 'FindWindowEx', 'FindWindowExA',
         'GetActiveWindow', 'GetForegroundWindow', 'GetFocus'
      1

    when 'GetWindowRect', 'GetClientRect'
      rect = args[1]
      if rect.is_a?(String) && rect.bytesize >= 16
        w = defined?(Graphics) ? Graphics.width : 544
        h = defined?(Graphics) ? Graphics.height : 416
        _write_bytes(rect, [0, 0, w, h].pack('l4'))
      end
      1

    when 'GetAsyncKeyState', 'GetKeyState'
      0

    when 'GetKeyboardState'
      buf = args[0]
      if buf.is_a?(String)
        _write_bytes(buf, "\x00".b * buf.bytesize)
      end
      1

    when 'SetWindowText', 'SetWindowTextA', 'SetWindowTextW'
      if defined?(System) && System.respond_to?(:set_window_title) && args[1].is_a?(String)
        System.set_window_title(args[1].to_s)
      end
      1

    when 'ShowWindow', 'SetWindowPos', 'MoveWindow', 'UpdateWindow',
         'AllocConsole', 'FreeConsole', 'ShowCursor', 'SetCursor',
         'AddFontResource', 'AddFontResourceA', 'AddFontResourceExA',
         'RemoveFontResource', 'RemoveFontResourceA', 'SendMessage', 'SendMessageA'
      1

    when 'GetModuleFileName', 'GetModuleFileNameA'
      dst = args[1]
      size = args[2].to_i
      name = "Game.exe"
      if dst.is_a?(String) && size > 0
        out = name.b.byteslice(0, [size - 1, dst.bytesize - 1, 0].max) || "".b
        _write_bytes(dst, out + "\x00".b)
        out.bytesize
      else
        0
      end

    else
      case @export[0]
      when 'p', 'P' then ""
      when 'v', 'V' then nil
      else 0
      end
    end
  end

  alias Call call

  private

  def _write_bytes(dst, bytes)
    return unless dst.is_a?(String)
    b = bytes.b
    n = b.bytesize < dst.bytesize ? b.bytesize : dst.bytesize
    return if n <= 0
    orig_enc = dst.encoding
    dst.force_encoding(Encoding::BINARY)
    dst[0, n] = b.byteslice(0, n)
    if orig_enc != Encoding::BINARY
      test = dst.dup.force_encoding(orig_enc)
      dst.force_encoding(orig_enc) if test.valid_encoding?
    end
  end

  def _decode_mb(raw, cp)
    if cp == CP_UTF8
      return raw.dup.force_encoding(Encoding::UTF_8)
                .encode(Encoding::UTF_8, invalid: :replace, undef: :replace)
    end
    # CP_ACP (0) or other codepages: accept valid UTF-8 first, else try CP932/Windows-31J
    utf8 = raw.dup.force_encoding(Encoding::UTF_8)
    return utf8 if utf8.valid_encoding?
    begin
      raw.dup.force_encoding(Encoding::Windows_31J)
         .encode(Encoding::UTF_8, invalid: :replace, undef: :replace)
    rescue StandardError
      utf8.encode(Encoding::UTF_8, invalid: :replace, undef: :replace)
    end
  end

  def _encode_mb(utf8, cp)
    return utf8 if cp == CP_UTF8
    # Keep UTF-8 for CP_ACP on PSP so POSIX paths & logs stay valid UTF-8
    # and utf82ansi / ansi2utf8 round-trip losslessly.
    utf8
  end

  def _read_ini(filename, section, key, default_val)
    fallback = default_val.nil? ? "" : default_val.to_s
    return fallback unless filename.is_a?(String) && !filename.empty?
    path = filename.tr('\\', '/')
    path = path.sub(/\A\.\//, '')
    return fallback unless File.exist?(path)
    sec_target = section.to_s.strip.downcase
    key_target = key.to_s.strip.downcase
    cur_sec = nil
    File.binread(path).each_line do |line|
      s = line.strip
      next if s.empty? || s.start_with?(';') || s.start_with?('#')
      if s.start_with?('[') && s.end_with?(']')
        cur_sec = s[1..-2].strip.downcase
      elsif cur_sec == sec_target && s.include?('=')
        k, v = s.split('=', 2)
        return v.strip if k.strip.downcase == key_target
      end
    end
    fallback
  rescue StandardError
    fallback
  end
end

MiniFFI = Win32API unless defined?(MiniFFI)
)RUBY";

#endif // PSP_WIN32API_H
