platform "rocboy-platform"
	requires { main! : List(Str) => I32 }
	exposes [Host]
	packages {}
	provides { "roc_main": main_for_host! }
	hosted {
		"roc_print_line": Host.print_line!,
		"roc_eprint_line": Host.eprint_line!,
		"roc_read_file": Host.read_file!,
		"roc_write_file": Host.write_file!,
		"roc_write_ppm": Host.write_ppm!,
		"roc_sdl_init": Host.sdl_init!,
		"roc_sdl_present": Host.sdl_present!,
		"roc_sdl_push_audio": Host.sdl_push_audio!,
		"roc_sdl_poll_input": Host.sdl_poll_input!,
		"roc_sdl_quit": Host.sdl_quit!,
		"roc_time_now_ms": Host.time_now_ms!,
		"roc_unix_time_secs": Host.unix_time_secs!,
		"roc_alloc_count": Host.alloc_count!,
	}
	targets: {
		inputs_dir: "targets/",
		x64glibc: { inputs: [app], output: Archive },
	}

import Host

main_for_host! : List(Str) => I32
main_for_host! = |args| main!(args)
