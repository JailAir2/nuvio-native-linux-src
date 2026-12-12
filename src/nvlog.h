// ONE FILE WITH THE EVIDENCE (v2.0).
//
// Launch the app with NUVIO_DEBUG_LOG=1 and everything the app prints about a
// search, the P2P engine, the pointer and the controller goes to
// ~/.local/share/nuvio-native-legacy/p2p-debug.log instead of the terminal.
// It holds, for one search: each addon asked, its HTTP status, the bytes and
// the entry count; each source kept or dropped with the reason; the engine
// state. It also holds every controller event and every focus move.
#ifndef NV_LOG_H
#define NV_LOG_H
// 1 when the log file is open. Cheap: one int read.
int nv_log_ativo(void);
// Opens the file and points stdout at it. Does nothing without the variable.
// Call once, first thing in main().
void nv_log_iniciar(void);
// Full path of the file, "" when the log is off.
const char *nv_log_caminho(void);
#endif
