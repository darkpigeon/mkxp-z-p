#!/usr/bin/env ruby
# Generates a minimal self-contained RPG Maker XP test project for mkxp-z PSP.
require 'zlib'
require 'fileutils'
require 'json'

out_dir = ARGV[0] || '/mnt/e/psp-tools/ppsspp/memstick/PSP/GAME/mkxpz'
FileUtils.mkdir_p(File.join(out_dir, 'Data'))
FileUtils.mkdir_p(File.join(out_dir, 'Audio', 'BGM'))
FileUtils.mkdir_p(File.join(out_dir, 'Audio', 'SE'))
FileUtils.mkdir_p(File.join(out_dir, 'Graphics', 'Pictures'))

# 1. Game.ini
File.write(File.join(out_dir, 'Game.ini'), <<~INI)
  [Game]
  Library=RGSS104E.dll
  Scripts=Data\\Scripts.rxdata
  Title=mkxp-z PSP Test
  RTP1=
  RTP2=
  RTP3=
INI

# 2. mkxp.json
mkxp_cfg = {
  rgssVersion: 1,
  printFPS: true,
  smoothScaling: 1,
  fixedAspectRatio: true,
  enableHires: false,
  enableSettings: false,
  enableReset: true,
  SESourceCount: 6,
  BGMTrackCount: 1
}
File.write(File.join(out_dir, 'mkxp.json'), JSON.pretty_generate(mkxp_cfg) + "\n")

# 3. Synthesize a short stereo 44.1 kHz WAV sound effect (C5-E5-G5 arpeggio chime)
def write_wav(path, duration_sec, freqs, volume = 0.35)
  rate = 44100
  channels = 2
  num_frames = (rate * duration_sec).to_i
  samples = Array.new(num_frames * channels, 0)
  seg = [num_frames / freqs.length, 1].max
  num_frames.times do |i|
    freq = freqs[[i / seg, freqs.length - 1].min]
    env = 1.0 - (i.to_f / num_frames)
    val = (Math.sin(2.0 * Math::PI * freq * i / rate) * volume * env * 32767).to_i
    val = -32768 if val < -32768
    val = 32767 if val > 32767
    samples[i * 2] = val
    samples[i * 2 + 1] = val
  end
  pcm = samples.pack('s<*')
  header = [
    'RIFF', 36 + pcm.bytesize, 'WAVE',
    'fmt ', 16, 1, channels, rate, rate * channels * 2, channels * 2, 16,
    'data', pcm.bytesize
  ].pack('A4VA4A4VvvVVvvA4V')
  File.binwrite(path, header + pcm)
end

write_wav(File.join(out_dir, 'Audio', 'SE', 'chime.wav'), 0.45, [523.25, 659.25, 783.99])
write_wav(File.join(out_dir, 'Audio', 'BGM', 'loop.wav'), 2.0, [261.63, 329.63, 392.00, 329.63], 0.22)

# Valid MPEG-1 Layer 3 (128 kbps, 44.1 kHz, Stereo, 417 bytes/frame) to exercise PSP Media Engine sceMp3
mp3_frame = [0xFF, 0xFB, 0x90, 0x00].pack('C4') + ("\x00" * 413)
File.binwrite(File.join(out_dir, 'Audio', 'BGM', 'me_test.mp3'), mp3_frame * 120)

# 4. Data/Scripts.rxdata
main_script = <<~'RUBY'
  puts "[RGSS] === mkxp-z PSP RGSS1 Boot Test ==="
  puts "[RGSS] Ruby: #{RUBY_DESCRIPTION}"
  puts "[RGSS] Graphics: #{Graphics.width}x#{Graphics.height} @ #{Graphics.frame_rate}fps (display #{Graphics.display_width}x#{Graphics.display_height})"

  # Test Plane (scrolling sky grid)
  sky_bmp = Bitmap.new(64, 64)
  sky_bmp.gradient_fill_rect(0, 0, 64, 64, Color.new(25, 45, 95), Color.new(45, 80, 145), true)
  sky_bmp.fill_rect(0, 0, 64, 2, Color.new(255, 255, 255, 40))
  sky_bmp.fill_rect(0, 0, 2, 64, Color.new(255, 255, 255, 40))
  plane = Plane.new
  plane.bitmap = sky_bmp
  plane.z = 0

  # Test Tilemap (procedural 256x128 tileset + 20x15 map)
  tileset_bmp = Bitmap.new(256, 128)
  # Tile 384 (row 0, col 0): grass
  tileset_bmp.fill_rect(0, 0, 32, 32, Color.new(48, 128, 64))
  tileset_bmp.fill_rect(4, 4, 4, 4, Color.new(72, 160, 88))
  tileset_bmp.fill_rect(20, 18, 4, 4, Color.new(36, 104, 48))
  # Tile 385 (row 0, col 1): stone path
  tileset_bmp.fill_rect(32, 0, 32, 32, Color.new(130, 125, 118))
  tileset_bmp.fill_rect(34, 2, 12, 12, Color.new(150, 145, 138))
  tileset_bmp.fill_rect(48, 16, 12, 12, Color.new(112, 108, 102))

  map_data = Table.new(20, 15, 3)
  priorities = Table.new(384 + 32)
  for y in 0...15
    for x in 0...20
      map_data[x, y, 0] = (y == 7 || y == 8) ? 385 : 384
    end
  end

  tile_vp = Viewport.new(20, 260, 600, 200)
  tile_vp.z = 10
  tilemap = Tilemap.new(tile_vp)
  tilemap.tileset = tileset_bmp
  tilemap.map_data = map_data
  tilemap.priorities = priorities
  puts "[RGSS] Tilemap initialized OK"

  # Test Window (procedural RMXP windowskin 192x128)
  wskin = Bitmap.new(192, 128)
  wskin.gradient_fill_rect(0, 0, 128, 128, Color.new(20, 35, 95, 220), Color.new(10, 15, 50, 220), true)
  # Border (128..192, 0..64)
  wskin.fill_rect(128, 0, 64, 64, Color.new(230, 235, 255, 255))
  wskin.fill_rect(132, 4, 56, 56, Color.new(0, 0, 0, 0))
  win = Window.new
  win.windowskin = wskin
  win.x = 20
  win.y = 16
  win.width = 410
  win.height = 176
  win.z = 50
  win.contents = Bitmap.new(win.width - 32, win.height - 32)
  win.contents.font.size = 20
  win.contents.font.color = Color.new(255, 255, 255)
  win.contents.draw_text(0, 0, 378, 28, "mkxp-z 2.4.2 on Sony PSP (GE)")
  win.contents.font.size = 16
  win.contents.font.color = Color.new(180, 235, 255)
  win.contents.draw_text(0, 34, 378, 24, "Ruby #{RUBY_VERSION} | GE Hardware Renderer")
  win.contents.font.color = Color.new(255, 230, 140)
  win.contents.draw_text(0, 62, 378, 24, "Audio: sceAudio + Media Engine MP3")
  puts "[RGSS] Window + FreeType text initialized OK"

  # Test rotating/bouncing Sprite
  spr_bmp = Bitmap.new(96, 96)
  spr_bmp.gradient_fill_rect(0, 0, 96, 96, Color.new(255, 90, 60), Color.new(255, 210, 50), false)
  spr_bmp.fill_rect(8, 8, 80, 80, Color.new(24, 24, 36, 180))
  spr_bmp.font.size = 22
  spr_bmp.font.color = Color.new(255, 255, 255)
  spr_bmp.draw_text(0, 32, 96, 32, "PSP", 1)

  sprite = Sprite.new
  sprite.bitmap = spr_bmp
  sprite.ox = 48
  sprite.oy = 48
  sprite.x = 530
  sprite.y = 110
  sprite.z = 60

  # Test Audio playback (BGM: MP3 via PSP Media Engine if present, else WAV; + SE WAV)
  begin
    bgm_name = File.exist?("Audio/BGM/me_test.mp3") ? "Audio/BGM/me_test" : "Audio/BGM/loop"
    Audio.bgm_play(bgm_name, 70, 100)
    Audio.se_play("Audio/SE/chime", 90, 100)
    puts "[RGSS] Audio BGM (#{bgm_name}) + SE started OK"
  rescue => e
    puts "[RGSS] Audio warning: #{e.class}: #{e.message}"
  end

  status_bmp = Bitmap.new(378, 52)
  status_spr = Sprite.new
  status_spr.bitmap = status_bmp
  status_spr.x = 36
  status_spr.y = 122
  status_spr.z = 70

  frame = 0
  loop do
    Graphics.update
    Input.update

    frame += 1
    plane.ox = (frame * 1) % 64
    plane.oy = (frame / 2) % 64
    tilemap.ox = (frame * 2) % 64
    tilemap.update

    sprite.angle = (frame * 2) % 360
    s = 1.0 + 0.15 * Math.sin(frame * 0.08)
    sprite.zoom_x = s
    sprite.zoom_y = s

    # Move sprite with D-pad / analog stick
    sprite.x -= 3 if Input.press?(Input::LEFT)
    sprite.x += 3 if Input.press?(Input::RIGHT)
    sprite.y -= 3 if Input.press?(Input::UP)
    sprite.y += 3 if Input.press?(Input::DOWN)
    if Input.trigger?(Input::C)
      Audio.se_play("Audio/SE/chime", 90, 100)
      sprite.flash(Color.new(255, 255, 255, 200), 10)
    end
    sprite.update

    if frame % 10 == 1
      status_bmp.clear
      status_bmp.font.size = 16
      status_bmp.font.color = Color.new(160, 255, 160)
      status_bmp.draw_text(0, 0, 378, 24, sprintf("Frame: %d  FPS: %.1f", frame, Graphics.average_frame_rate))
      btns = []
      btns << "UP" if Input.press?(Input::UP)
      btns << "DN" if Input.press?(Input::DOWN)
      btns << "LT" if Input.press?(Input::LEFT)
      btns << "RT" if Input.press?(Input::RIGHT)
      btns << "C(X)" if Input.press?(Input::C)
      btns << "B(O)" if Input.press?(Input::B)
      status_bmp.font.color = Color.new(220, 220, 255)
      status_bmp.draw_text(0, 24, 378, 24, "Input: " + (btns.empty? ? "(press D-pad / X)" : btns.join(" ")))
    end

    if frame == 50
      begin
        Graphics.screenshot("psp_screenshot.png")
        puts "[RGSS] Screenshot saved OK -> psp_screenshot.png"
      rescue => e
        puts "[RGSS] Screenshot error: #{e.class}: #{e.message}"
      end
    end

    if frame == 65
      begin
        Graphics.freeze
        sprite.tone = Tone.new(40, 20, -20, 0)
        Graphics.transition(15)
        puts "[RGSS] Graphics.freeze + transition(15) OK"
      rescue => e
        puts "[RGSS] Transition error: #{e.class}: #{e.message}"
      end
    end

    if frame == 1 || frame % 40 == 0
      puts sprintf("[RGSS] HEARTBEAT frame=%d fps=%.1f live_objs=%d",
                   frame, Graphics.average_frame_rate, GC.stat[:heap_live_slots])
    end
  end
RUBY

scripts = [
  [1, "Main", Zlib::Deflate.deflate(main_script)]
]
File.binwrite(File.join(out_dir, 'Data', 'Scripts.rxdata'), Marshal.dump(scripts))
puts "Generated RMXP test project at #{out_dir}"
