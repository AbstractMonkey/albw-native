"""Function-table entries that are not functions (USA addresses), shared by tools/build_decomp.py
(never built) and tools/gen_data.py (never relocated as function pointers). No imports: safe for
any tool to import.

Mid-function blocks of a switch (`switchD_xxx::caseD_..`) that the function table lists as
functions: live registers / the parent's frame, not callable C functions (native/compilefix).
The second group: albw-decomp-ai 10a229df shared/not_starts.txt (switch-case fragments upstream
removed from its function table; each parent function is matched or has a native override). A
data word that happens to equal one of these addresses (001AD3DC: a word of packed data at
0x00717C50) is plain data, never `.long func_<ADDR>`."""

V4_NOT_FUNCTIONS = frozenset({
    "003E5518", "003E5520", "0056B010", "0056B050", "0056B088", "0056B0C0", "0056B0F8",
    "0010FC34", "001AD3DC", "001AD404", "001B3778", "002589D8", "0030AC74", "0035005C",
    "0035008C", "003CF11C", "00457904", "004C2B24", "004E015C", "004FA420", "005158F4", "005AD49C",
})
