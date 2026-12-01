app [main!] { pf: platform "../platform/main.roc" }

import pf.Host
import Cart
import State
import Core

Config := {
	rom_path : Str,
	headless : Bool,
	is_cgb : Bool,
	model_explicit : Bool,
	frames : U64,
	screenshot_path : Str,
	scale : U32,
	print_serial : Bool,
	bench : Bool,
}

parse_args : List(Str) -> Try(Config, Str)
parse_args = |args| {
	var $cfg = Config.{
		rom_path: "",
		headless: False,
		is_cgb: False,
		model_explicit: False,
		frames: 120,
		screenshot_path: "",
		scale: 4,
		print_serial: False,
		bench: False,
	}
	var $i = 1.U64
	while $i < args.len() {
		arg = match args.get($i) {
			Ok(a) => a
			Err(_) => ""
		}
		if arg == "--headless" {
			$cfg = { ..$cfg, headless: True }
		} else if arg == "--serial" {
			$cfg = { ..$cfg, print_serial: True }
		} else if arg == "--bench" {
			$cfg = { ..$cfg, bench: True, headless: True }
		} else if arg == "--model" {
			$i = $i.plus_wrap(1)
			m = match args.get($i) {
				Ok(v) => v
				Err(_) => ""
			}
			if m == "cgb" or m == "CGB" or m == "gbc" or m == "GBC" {
				$cfg = { ..$cfg, is_cgb: True, model_explicit: True }
			} else {
				$cfg = { ..$cfg, is_cgb: False, model_explicit: True }
			}
		} else if arg == "--frames" {
			$i = $i.plus_wrap(1)
			fstr = match args.get($i) {
				Ok(v) => v
				Err(_) => "120"
			}
			fnum = U64.from_str(fstr) ?? 120
			$cfg = { ..$cfg, frames: fnum }
		} else if arg == "--screenshot" {
			$i = $i.plus_wrap(1)
			p = match args.get($i) {
				Ok(v) => v
				Err(_) => ""
			}
			$cfg = { ..$cfg, screenshot_path: p }
		} else if arg == "--scale" {
			$i = $i.plus_wrap(1)
			sstr = match args.get($i) {
				Ok(v) => v
				Err(_) => "4"
			}
			snum = U32.from_str(sstr) ?? 4
			$cfg = { ..$cfg, scale: snum }
		} else if arg == "-h" or arg == "--help" {
			return Err("Usage: rocboy [--headless] [--model dmg|cgb] [--frames N] [--screenshot out.ppm] [--scale N] [--serial] [--bench] <rom.gb|rom.gbc>")
		} else {
			$cfg = { ..$cfg, rom_path: arg }
		}
		$i = $i.plus_wrap(1)
	}
	if $cfg.rom_path == "" {
		return Err("Usage: rocboy [--headless] [--model dmg|cgb] [--frames N] [--screenshot out.ppm] [--scale N] [--serial] [--bench] <rom.gb|rom.gbc>")
	}
	Ok($cfg)
}

main! : List(Str) => I32
main! = |args| {
	cfg = match parse_args(args) {
		Ok(c) => c
		Err(msg) => {
			Host.eprint_line!(msg)
			return 1
		}
	}

	rom = Host.read_file!(cfg.rom_path)
	if rom.is_empty() {
		Host.eprint_line!("Failed to read ROM: ${cfg.rom_path}")
		return 1
	}

	# Auto-detect CGB if not explicitly specified (from cartridge header 0x0143)
	is_cgb = if cfg.model_explicit {
		cfg.is_cgb
	} else {
		flag = match rom.get(0x0143) {
			Ok(b) => b
			Err(_) => 0
		}
		flag == 0x80 or flag == 0xC0
	}

	if cfg.headless {
		run_headless!(cfg, rom, is_cgb)
	} else {
		run_sdl!(cfg, rom, is_cgb)
	}
}

run_headless! : Config, List(U8), Bool => I32
run_headless! = |cfg, rom, is_cgb| {
	var $gb = State.new(rom, is_cgb, cfg.print_serial, False)
	allocs_before = Host.alloc_count!({})
	t0 = Host.time_now_ms!({})

	var $frame = 0.U64
	while $frame < cfg.frames {
		$gb = Core.step_frame($gb)
		$frame = $frame.plus_wrap(1)
	}

	t1 = Host.time_now_ms!({})
	allocs_after = Host.alloc_count!({})

	if cfg.print_serial and !$gb.serial.out_bytes.is_empty() {
		txt = match Str.from_utf8($gb.serial.out_bytes) {
			Ok(s) => s
			Err(_) => "(non-utf8 serial output)"
		}
		Host.print_line!(txt)
	}

	if cfg.screenshot_path != "" {
		rc = Host.write_ppm!(cfg.screenshot_path, $gb.ppu.fb, 160, 144)
		if rc != 0 {
			Host.eprint_line!("Failed to write screenshot: ${cfg.screenshot_path}")
			return 1
		}
	}

	if cfg.bench {
		elapsed = t1.minus_wrap(t0)
		allocs = allocs_after.minus_wrap(allocs_before)
		fps = if elapsed > 0 { cfg.frames.times_wrap(1000).div_trunc_by(elapsed) } else { 0 }
		Host.print_line!("Frames: ${cfg.frames.to_str()} | Time: ${elapsed.to_str()} ms | FPS: ${fps.to_str()} | Allocs: ${allocs.to_str()}")
	}
	0
}

run_sdl! : Config, List(U8), Bool => I32
run_sdl! = |cfg, rom, is_cgb| {
	rc = Host.sdl_init!("RocBoy", cfg.scale)
	if rc != 0 {
		return 1
	}

	sav_path = "${cfg.rom_path}.sav"
	var $gb = State.new(rom, is_cgb, cfg.print_serial, True)
	if $gb.cart.has_battery and $gb.cart.has_ram {
		saved = Host.read_file!(sav_path)
		if !saved.is_empty() {
			$gb = { ..$gb, cart: Cart.load_ram($gb.cart, saved) }
		}
	}

	var $running = True
	while $running {
		inp = Host.sdl_poll_input!({})
		if inp.bitwise_and(0x100) != 0 {
			$running = False
		} else {
			if inp.bitwise_and(0x400) != 0 {
				prev_ram = $gb.cart.ram
				has_bat = $gb.cart.has_battery and $gb.cart.has_ram
				$gb = State.new(rom, is_cgb, cfg.print_serial, True)
				if has_bat {
					$gb = { ..$gb, cart: Cart.load_ram($gb.cart, prev_ram) }
				}
			}
			buttons = inp.bitwise_and(0xFF).to_u8_wrap()
			$gb = Core.update_joypad($gb, buttons)
			$gb = Core.step_frame($gb)
			fast_fwd = inp.bitwise_and(0x200) != 0
			Host.sdl_present!($gb.ppu.fb, if fast_fwd { 0 } else { 1 })
			if !$gb.apu.samples.is_empty() {
				Host.sdl_push_audio!($gb.apu.samples)
				$gb = { ..$gb, apu: { ..$gb.apu, samples: List.with_capacity(2048) } }
			}
		}
	}

	if $gb.cart.has_battery and $gb.cart.has_ram {
		_ = Host.write_file!(sav_path, $gb.cart.ram)
	}

	Host.sdl_quit!({})
	0
}
