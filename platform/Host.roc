Host := [].{
	print_line! : Str => {}
	eprint_line! : Str => {}
	read_file! : Str => List(U8)
	write_file! : Str, List(U8) => U8
	write_ppm! : Str, List(U32), U32, U32 => U8
	sdl_init! : Str, U32 => U8
	sdl_present! : List(U32), U8 => {}
	sdl_push_audio! : List(I16) => {}
	sdl_poll_input! : {} => U32
	sdl_quit! : {} => {}
	time_now_ms! : {} => U64
	unix_time_secs! : {} => U64
	alloc_count! : {} => U64
}
