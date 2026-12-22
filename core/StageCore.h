#ifndef STAGE_CORE_H
#define STAGE_CORE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
uint32_t st_crc32(const uint8_t *bytes, size_t count, uint32_t seed);
/* KRONOS Global User Octave Scale parameter (integer, signed 21-bit).
   Channel/slot 0..15, pitch class 0..11, cents -99..99. Volatile edit only:
   no mode change, Program assignment or Global Write request is sent. */
size_t st_kronos_scale_change(int channel, int slot, int pitch_class, int cents,
                              uint8_t *output, size_t capacity);
/* Genos2 documented Main/Sub scale and six explicit part switches.
   part_mask bits: Left, Style, Multi Pad, Right1, Right2, Right3. The
   receiver must route SysEx to the Song reception path. Does not write flash. */
size_t st_genos2_scale_change(int type, const int16_t *cents, uint8_t part_mask,
                              uint8_t *output, size_t capacity);
/* XG Song-part tuning only. This does not address Yamaha panel voices. */
size_t st_yamaha_song_scale(int device, int part, const int16_t *cents,
                             uint8_t *output, size_t capacity);
typedef struct {
    double bpm;
    double confidence;
    double first_beat_seconds;
    int ambiguous;
} STAnalysis;
/* RMS envelope, evenly sampled; returns 0 for insufficient/non-finite data. */
int st_analyze(const float *envelope, size_t count, double hop_seconds, STAnalysis *result);
/* Fractional bars for a duration, quarter-note BPM and an explicit time signature.
   Returns -1 for unknown tempo or invalid input; does not infer a downbeat. */
double st_bar_count(double duration, double bpm, int numerator, int denominator);
/* Explicit source-time -> quarter-beat anchors. No automatic downbeat claim.
   Plan includes short overlap handles; output_begin/end exclude handles. */
typedef struct { double seconds, quarter; } STWarpPoint;
typedef struct {
    double start, end, bpm, deviation;
    int bars, matched, cells;
    /* A repeated accent pattern can suggest another meter even if auto-fit
       declines. Never change the project meter without a user action. */
    int hint_numerator, hint_denominator, hint_bars;
    double hint_bpm;
} STLiveGrid;
size_t st_live_grid(const float *envelope,size_t count,double hop,double duration,double detected,
                    int numerator,int denominator,double subdivision,int bars,
                    int requested,STWarpPoint *out,size_t cap,STLiveGrid *info);

typedef struct {
    int64_t source_begin, source_end, output_begin, output_end;
    uint32_t leading, trailing;
    double rate;
} STWarpSegment;
size_t st_warp_plan(const STWarpPoint *points, size_t count, double sample_rate,
                    int64_t source_frames, double target_bpm,
                    STWarpSegment *segments, size_t capacity);
double st_warp_quarter(const STWarpPoint *points, size_t count, double source_seconds);
/* Host-time scheduling offset, +manual_ms means later audio. -1 on invalid. */
double st_sync_node_start(double beat_host, double latency_seconds, double manual_ms);
/* Keep the selected musical boundary fixed. Reproject it on each clock read.
   Return 0 to wait, 1 to submit to the player, -1 if invalid or too late. */
typedef struct {
    double beat_host;
    double recheck_seconds;
} STLaunchPlan;
int st_sync_launch(double target_quarter, double current_quarter, double clock_host,
                   double bpm, double now, double latency_seconds, double manual_ms,
                   STLaunchPlan *plan);
/* Lock-free mono click generator. set: one UI producer; render: one audio
   consumer. Host anchor is the musical quarter position at that host time. */
typedef struct STClick STClick;
STClick *st_click_create(void);
void st_click_destroy(STClick *click);
int st_click_set(STClick *click, int enabled, double host, double quarter,
                 double bpm, int numerator, int denominator, double gain,
                 double presentation_latency, uint64_t epoch);
int st_click_render(STClick *click, double host, double sample_rate,
                    float *mono, size_t frames);
/* 32 temporal-energy bins + 16 log-frequency magnitudes. Stereo channels
   contribute independently, so opposite phases do not cancel. 1=usable,
   0=quiet, -1=invalid input. Shorter than 16 frames must stay ungrouped. */
int st_slice_fingerprint(const float *left, const float *right, size_t frames,
                         double sample_rate, float *features, size_t capacity);
/* Assign each of up to 513 hits to a representative. Returns group count,
   0 on invalid input/over-128 groups. Quiet/unusable hits remain separate. */
size_t st_slice_groups(const float *features, size_t count, double similarity,
                       int *groups, size_t capacity);
/* Sorted transient times, seconds. Capacity limits output; never writes past it. */
size_t st_slices(const float *envelope, size_t count, double hop_seconds,
                 double sensitivity, double *times, size_t capacity);
/* Time-Slice placement. st_refine_onsets moves each time (seconds) to the
   sample-exact attack within -window..+window/2. st_slice_targets maps onsets
   through the beat map, snaps within tolerance (quarters) to the grid and
   returns slice count with src/dst seconds (dst 0 = map start). st_slice_place
   renders one channel: slices unstretched at dst, 1.5 ms crossfades. */
size_t st_refine_onsets(const float *mono,size_t frames,double rate,double *times,size_t count,double window);
size_t st_slice_targets(const STWarpPoint *map,size_t map_count,const double *onsets,size_t count,
                        double grid,double tolerance,double bpm,double *src,double *dst,size_t capacity);
int st_slice_place(const float *in,size_t frames,double rate,const double *src,const double *dst,size_t count,
                   double src_end,double dst_end,float *out,size_t out_frames);
/* Filename hints: C4=60, note60, vel100/v100; flags: 1=root, 2=velocity. */
int st_name_hint(const char *filename, int *note, int *velocity);
/* Fill non-overlapping zones around sorted unique anchors, inclusive bounds. */
int st_zone_bounds(const int *anchors, size_t count, int target, int minimum,
                   int maximum, int *low, int *high);
/* Bounded autosampling plan; returns job count, 0 on invalid/over-128 plans. */
size_t st_sample_plan(int first, int last, int step, const int *velocities,
                      size_t layers, int *notes, int *strengths, size_t capacity);
typedef struct {
    char sample[512];
    int root, low, high, velocity_low, velocity_high;
    double tune, volume_db, attack, decay, sustain, release, cutoff;
    uint32_t loop_start, loop_end; /* SFZ inclusive end, source sample frames */
    uint8_t continuous_loop;
} STSfzRegion;
size_t st_sfz_parse_pan(const char *text, STSfzRegion *regions, double *pan,
                        size_t capacity, char *error, size_t error_capacity);
/* Strict documented SFZ subset. Unknown opcodes fail, never silently disappear. */
size_t st_sfz_parse(const char *text, STSfzRegion *regions, size_t capacity,
                    char *error, size_t error_capacity);
/* Structural inspection of the Audio Phraser SMF0/CASM/AASM/AFil layout.
   Opaque audio analysis payload is preserved, not certified or synthesized. */
/* Yamaha style file (.sty/.prs/.bcs/.sst, SFF1/SFF2): read-only inspection.
   Sections come from SMF markers, voices from the SInt part, chord tables from CASM/Sdec.
   format: 1 = SFF1, 2 = SFF2 (includes SFF GE). fingerprint ignores name/text events. */
typedef struct {
    char name[64]; char audio_name[64];
    double bpm; uint32_t ticks_per_quarter, numerator, denominator;
    uint32_t sections, wrong_channel_notes, hanging_notes, crossing_notes, ots_count;
    uint8_t format, has_casm, has_ots, has_music_finder, has_audio_assembly, has_audio_data;
    uint64_t fingerprint;
} STStyInfo;
typedef struct {
    char name[24]; uint32_t start_tick, end_tick; double bars;
    uint32_t notes[8]; /* style channels 9-16 */
    uint8_t in_casm;
} STStySection;
typedef struct { uint8_t used, msb, lsb, program; } STStyVoice;
/* Returns the number of sections (may exceed capacity) or -1 if the file is no readable style. */
int st_yamaha_sty_info(const uint8_t *bytes, size_t count, STStyInfo *info,
                       STStySection *sections, size_t capacity, STStyVoice *voices8);
typedef struct { double bpm; uint32_t numerator, denominator, ticks_per_quarter, sections, audio_bytes; } STAusInfo;
int st_yamaha_aus_info(const uint8_t *bytes, size_t count, STAusInfo *info);
/* Linked Audio Phraser sections, PCM16 LE stereo 44.1kHz only.
   Beat points are metadata, not waveform beat guesses. Offsets refer to input.
   regular_grid is 0 for timing that needs a separate warp renderer. */
typedef struct {
    char name[64]; uint64_t pcm_offset, pcm_bytes;
    uint32_t frames, rate; double quarter_beats; uint8_t regular_grid;
} STAusSection;
size_t st_yamaha_aus_sections(const uint8_t *bytes, size_t count, STAusSection *sections, size_t capacity);
size_t st_yamaha_aus_wav(const uint8_t *bytes, size_t count, size_t section, uint8_t *output, size_t capacity);
/* Exact BPnt source-frame / 16.16 quarter positions, up to 513 anchors. */
size_t st_yamaha_aus_warp(const uint8_t *bytes, size_t count, size_t section, STWarpPoint *points, size_t capacity);
/* Open PPF project container. Not encrypted CPF and not an instrument-specific
   PPI/CPI installer. Vendor YEM compiles these projects for the selected device. */
typedef struct { char name[129],uid[41]; uint32_t blobs,voices,waves,audio_styles; } STPpfInfo;
int st_yamaha_ppf_info(const uint8_t *bytes, size_t count, STPpfInfo *info);
typedef struct STPpfWriter STPpfWriter;
STPpfWriter *st_yamaha_ppf_create(const char *name, const char *uid, const uint8_t *png, size_t count);
void st_yamaha_ppf_destroy(STPpfWriter *writer);
int st_yamaha_ppf_add(STPpfWriter *writer, const char *uid, const char *name,
                       const char *extension, const char *icon, const uint8_t *payload, size_t count);
/* File-backed payloads avoid holding an entire expansion pack in RAM. */
int st_yamaha_ppf_add_file(STPpfWriter *writer, const char *uid, const char *name,
                            const char *extension, const char *icon, const char *path);
size_t st_yamaha_ppf_file(const STPpfWriter *writer, uint8_t *output, size_t capacity);
int st_yamaha_ppf_write_file(const STPpfWriter *writer, const char *path);
/* Mono PCM16 big-endian FORM/YTWV sample used inside open PPF. Loop end is
   exclusive in this API, inclusive in the emitted AIFF MARK positions. */
size_t st_yamaha_ytwv(const int16_t *pcm, size_t frames, int looped, uint32_t loop_start,
                      uint32_t loop_end, uint8_t *output, size_t capacity);
size_t st_yamaha_ytwv_header(size_t frames, int looped, uint32_t loop_start,
                             uint32_t loop_end, uint8_t *output, size_t capacity);
/* Experimental native Audio Phraser writer. Beat grid comes from explicitly
   assigned bars; onset/SPnt layout inferred from real exports. No hardware
   acceptance claim. Source WAV: PCM16 LE stereo 44.1kHz. Section IDs follow
   Intro A-C, Main A-D, Fill AA/BB/CC/DD, Fill BA (Break), Ending A-C. */
typedef struct STAusWriter STAusWriter;
STAusWriter *st_aus_writer_create(double bpm, int numerator, int denominator);
void st_aus_writer_destroy(STAusWriter *writer);
int st_aus_writer_add(STAusWriter *writer, int section, int bars, const uint8_t *wav, size_t count);
size_t st_aus_writer_file(const STAusWriter *writer, uint8_t *output, size_t capacity);

/* Kronos PCG: validated, checksum-preserving edits of existing bank objects.
   No fresh engine initialization, set-list edits or automatic cross-bank relocation. */
typedef struct { char tag[5]; uint32_t count, entry_size, bank_id; } STPcgBank;
int st_pcg_validate(const uint8_t *bytes, size_t count);
size_t st_pcg_banks(const uint8_t *bytes, size_t count, STPcgBank *banks, size_t capacity);
int st_pcg_name(const uint8_t *bytes, size_t count, size_t bank, size_t entry, char *name, size_t capacity);
int st_pcg_rename(uint8_t *bytes, size_t count, size_t bank, size_t entry, const char *name);
int st_pcg_copy_entry(uint8_t *bytes, size_t count, size_t bank, size_t source, size_t target);
/* Merge: copy entry of a bank in another PCG into this one. Same bank tag,
   object version and entry size required. References are copied unchanged. */
int st_pcg_merge_entry(uint8_t *bytes, size_t count, size_t bank, size_t target,
                       const uint8_t *source, size_t source_count, size_t source_bank, size_t source_entry);
// HD-1 object version 5 only. IDs 0..19: ten controls per oscillator.
int st_pcg_hd1_get(const uint8_t *bytes, size_t count, size_t bank, size_t entry, size_t parameter, int *value);
int st_pcg_hd1_set(uint8_t *bytes, size_t count, size_t bank, size_t entry, size_t parameter, int value);
int st_pcg_hd1_values(const uint8_t *bytes, size_t count, size_t bank, size_t entry, int *values, size_t capacity);
/* Explicit Sampling Mode references (legacy RAM UUID), HD-1 object v5.
   stereo=1 uses two consecutive mono multisamples, OSC1 L / OSC2 R.
   This edits a selected template program; external sample loading is required. */
int st_pcg_hd1_ram(uint8_t *bytes, size_t count, size_t bank, size_t entry,
                   uint32_t first_multisample, int stereo, uint8_t velocity_low, uint8_t velocity_high);
/* Up to eight contiguous descending velocity layers, one mono multisample
   per channel and layer. Arrays are highest-velocity layer first; each next
   high must equal previous low minus one. No velocity crossfades. */
int st_pcg_hd1_ram_layers(uint8_t *bytes, size_t count, size_t bank, size_t entry,
                          uint32_t first_multisample, int stereo,
                          const uint8_t *lows, const uint8_t *highs, size_t layers);
/* HD-1 User Sample Bank. The 16 UUID bytes have the same order as in #uuid.
   The bank starts at MS0, with adjacent left and right maps for stereo. */
int st_pcg_hd1_user_layers(uint8_t *bytes, size_t count, size_t bank, size_t entry,
                           const uint8_t *uuid, int stereo,
                           const uint8_t *lows, const uint8_t *highs, size_t layers);
/* Version-5 Program object, kind 0=HD-1, 1=EXi, 4960 bytes. A replacement
   retains the EXi Algorithm Type selectors; selecting another engine needs
   an initialized object and is intentionally not an arbitrary byte edit. */
size_t st_pcg_program(const uint8_t *bytes, size_t count, size_t bank, size_t entry,
                      int *kind, uint8_t *output, size_t capacity);
int st_pcg_replace_program(uint8_t *bytes, size_t count, size_t bank, size_t entry,
                            const uint8_t *object, size_t object_size);
/* Existing native Combi object version 3, 7810 bytes. */
size_t st_pcg_combi(const uint8_t *bytes, size_t count, size_t bank, size_t entry,
                    uint8_t *output, size_t capacity);
int st_pcg_replace_combi(uint8_t *bytes, size_t count, size_t bank, size_t entry,
                          const uint8_t *object, size_t object_size);
/* Kronos Sets (KronosSets.cpp). kind 0 = Program (bank index 0..19: INT-A..F,
   U-A..G, U-AA..GG), 1 = Combi (0..13: INT-A..G, U-A..G). Set List slots and
   Combi timbres store Program banks as KORG raw codes (0..5, 17..30).
   Engine 1 = HD-1 (PBK1), 2 = EXi (MBK1), 0 = Combi. Category -1 if unknown. */
/* Finer loop analysis. Onsets per band (low < 150 Hz, mid, high > 4 kHz) and
   their weighted sum; whole-file beat tracking with sub-frame beat times;
   loop seam check; share of onsets on a 1/16 grid after rendering. */
typedef struct { double bpm, deviation_percent, drum_clarity, confidence; int beats; double first_beat; } STBeatTrack;
typedef struct { double click, level_jump_db, rhythm_error_ms; int ok; } STLoopSeam;
typedef struct { double on_grid_percent, mean_offset_ms; int onsets; } STGridCheck;
size_t st_band_onsets(const float *mono, size_t frames, double rate, double hop_seconds,
                      float *low, float *mid, float *high, float *combined, size_t capacity, double *actual_hop);
typedef struct STBandOnsets STBandOnsets;
/* Same analysis in pieces, for long files. */
STBandOnsets *st_band_open(double rate, double hop_seconds, double *actual_hop);
int st_band_push(STBandOnsets *state, const float *mono, size_t frames);
size_t st_band_count(const STBandOnsets *state);
size_t st_band_finish(const STBandOnsets *state, float *low, float *mid, float *high, float *combined, size_t capacity);
void st_band_close(STBandOnsets *state);
size_t st_beat_track(const float *onset, size_t count, double hop_seconds, double bpm_hint,
                     double *beats, size_t capacity, STBeatTrack *info);
int st_loop_seam(const float *mono, size_t frames, double rate, double start, double end, double beat_seconds, STLoopSeam *seam);
int st_grid_check(const float *onset, size_t count, double hop_seconds, double start, double end, double beat_seconds, STGridCheck *check);
typedef struct { char name[25]; int category, sub_category, engine, free, used;
  int timbre_program[16], timbre_bank[16], timbre_status[16], timbre_channel[16], timbre_volume[16];
  int osc_mode, drum_kit[2], wave_sequences, wave_sequence[8], sampling_ram, exs, user_banks;
  uint8_t user_bank[4][16]; } STKxEntry;
typedef struct { char name[25]; int type, color, font, bank, number, hold, volume, transpose, track, empty;
  char comment[513]; } STKxSlot;
typedef struct { int copied, reused, renamed, unresolved, bank, number, kits, wave_sequences, external; } STKxTransfer;
int st_kx_bank(const uint8_t *bytes, size_t count, int kind, int bank);
int st_kx_has_setlists(const uint8_t *bytes, size_t count);
int st_kx_entry(const uint8_t *bytes, size_t count, int kind, int bank, int number, STKxEntry *entry);
int st_kx_list(const uint8_t *bytes, size_t count, int kind, int bank, STKxEntry *entries, size_t capacity);
int st_kx_setlist_name(const uint8_t *bytes, size_t count, int list, char *name, size_t capacity);
int st_kx_setlist_rename(uint8_t *bytes, size_t count, int list, const char *name);
int st_kx_slot_get(const uint8_t *bytes, size_t count, int list, int slot, STKxSlot *value);
int st_kx_slot_set(uint8_t *bytes, size_t count, int list, int slot, const STKxSlot *value);
int st_kx_slot_move(uint8_t *bytes, size_t count, int list, int from, int to);
int st_kx_slot_clear(uint8_t *bytes, size_t count, int list, int slot);
/* Copies a Program or Combi with all stored Programs it plays into free
   (Init-named, unreferenced) USER slots of the target. Identical sounds are
   reused; another sound with the same name is renamed "Name 2".
   1 = ok, -1 = no free slot, -2 = no matching target bank, -3 = source missing. */
int st_kx_transfer(uint8_t *target, size_t target_count, const uint8_t *source, size_t source_count,
                   int kind, int bank, int number, int preferred_bank, STKxTransfer *result);
int st_kx_transfer_slot(uint8_t *target, size_t target_count, const uint8_t *source, size_t source_count,
                        int list, int slot, int target_list, int target_slot, STKxTransfer *result);
/* Before a transfer: status 0 = new, 1 = identical sound in the target,
   2 = same sample source (HD-1 oscillator zones) with other settings,
   3 = same name with other settings. bank/number/name: the target sound. */
typedef struct { int status, bank, number; char name[25]; } STKxMatch;
int st_kx_match(const uint8_t *target, size_t target_count, const uint8_t *source, size_t source_count,
                int kind, int bank, int number, STKxMatch *result);
/* Like st_kx_transfer, but the top-level sound overwrites target_bank/target_number. */
int st_kx_transfer_over(uint8_t *target, size_t target_count, const uint8_t *source, size_t source_count,
                        int kind, int bank, int number, int target_bank, int target_number, STKxTransfer *result);
int st_kx_blank(uint8_t *bytes, size_t count, int clear_user);
int st_kx_free_count(const uint8_t *bytes, size_t count, int kind, int bank);
int st_kx_duplicates(const uint8_t *bytes, size_t count, int kind);
/* Drum Kits (kind 2) / Wave Sequences (kind 3) stored in the file and how
   many of them stored HD-1 Programs play. Returns stored count, -1 on error. */
int st_kx_dw_count(const uint8_t *bytes, size_t count, int kind, int *referenced, int *missing);
/* Played Drum Kits / Wave Sequences whose record holds this sample bank UUID. */
int st_kx_dw_uses(const uint8_t *bytes, size_t count, int kind, const uint8_t *uuid);
/* Set one SNG timbre to an internal Program. Internal Program bank index
   0..30 follows KORG's INT-A..U-GG enumeration, not MIDI bank select bytes.
   Sets a plain audible track (L/R, full key/velocity range, no transpose).
   Does not relocate PCG data on the actual instrument. */
int st_kronos_sng_assign_program(uint8_t *bytes, size_t count, size_t song,
                                 uint8_t track, uint8_t program_bank, uint8_t program);
/* Kronos sampling data, not PCG/Combi/engine parameters. KSF loop end inclusive. */
typedef struct { uint8_t root, top; int8_t tune; char sample[12]; } STKorgRegion;
size_t st_korg_ksf(const int16_t *pcm, size_t frames, uint32_t rate, const char *name,
                   uint32_t number, int loop, uint32_t first, uint32_t last,
                   uint8_t *output, size_t capacity);
size_t st_korg_kmp(const STKorgRegion *regions, size_t count, const char *name,
                   uint32_t number, uint8_t *output, size_t capacity);
/* Bounded Korg PCM import. Unsupported compression, shared-ROM references,
   reverse/non-transposing playback and unexplained level/filter data fail
   explicitly instead of being silently discarded. */
typedef struct { uint8_t low, high, root; int8_t tune; char sample[13]; } STKmpImportRegion;
typedef struct {
    uint32_t rate, frames, first, loop_start, loop_end;
    uint8_t looped, bits;
    char name[25];
} STKsfInfo;
size_t st_kmp_import(const uint8_t *bytes, size_t count, STKmpImportRegion *regions, size_t capacity);
/* A KSC pair is built from the actual files. Paths are relative to the
   same-stem directory. Both scripts are emitted only for a complete graph. */
typedef struct STKscBank STKscBank;
STKscBank *st_ksc_create(const uint8_t *uuid, const char *bank_name);
void st_ksc_destroy(STKscBank *bank);
int st_ksc_add(STKscBank *bank, const char *path, const uint8_t *data, size_t size);
size_t st_ksc_script(const STKscBank *bank, int streaming, uint8_t *output, size_t capacity);
int st_ksf_info(const uint8_t *bytes, size_t count, STKsfInfo *info);
size_t st_ksf_wav(const uint8_t *bytes, size_t count, uint8_t *output, size_t capacity);
typedef struct {
    uint32_t start, end, rate;
    uint16_t link, type; /* mono=1, right=2, left=4; stereo links reciprocal */
    uint8_t root;
    char name[20];
    uint32_t loop_start, loop_end; /* absolute frames; end exclusive */
} STSoundFontSample;
typedef struct {
    uint16_t sample;
    uint8_t low, high, velocity_low, velocity_high, root;
    int16_t pan; /* -500 left, +500 right */
    double tune_cents, level, attack, decay, sustain, release, cutoff;
    uint8_t continuous_loop;
} STSoundFontZone;
typedef struct { char name[21]; uint16_t bank, program; } STSoundFontPreset;
typedef struct {
    STSoundFontZone zone;
    uint32_t first, end, loop_start, loop_end, rate, pcm_offset;
    char name[21];
} STSoundFontImportZone;
/* PCM16 SoundFont 2.x reader. Resolves preset/instrument global/local zones;
   unsupported synthesis/modulation is reported, not silently approximated. */
size_t st_sf2_presets(const uint8_t *bytes,size_t count,STSoundFontPreset *presets,size_t capacity,char *error,size_t error_capacity);
size_t st_sf2_import(const uint8_t *bytes,size_t count,size_t preset,STSoundFontImportZone *zones,size_t capacity,char *error,size_t error_capacity);
/* SoundFont 2.01, one preset/instrument; explicit mono/stereo PCM16 zones.
   Pool includes at least 46 zero guard frames after each sample.
   Size query validates metadata and guard samples; never truncates output.
   Continuous sample loops supported. No proprietary engine parameters, mono/legato or native PCG synthesis. */
size_t st_sf2_file(const int16_t *pcm, size_t frames,
                   const STSoundFontSample *samples, size_t sample_count,
                   const STSoundFontZone *zones, size_t zone_count,
                   const char *name, uint8_t *output, size_t capacity);
/* Elapsed source seconds, not modulo loop position. Zero means stop/re-anchor. */
double st_sync_rate(double base_rate, double expected_source_seconds, double actual_source_seconds);
typedef struct STClock STClock;
STClock *st_clock_create(void);
void st_clock_destroy(STClock *clock);
void st_clock_reset(STClock *clock);
/* Process on one serial MIDI queue. Timestamp is monotonic seconds. */
void st_clock_byte(STClock *clock, uint8_t byte, double timestamp);
double st_clock_bpm(const STClock *clock);
int st_clock_running(const STClock *clock);
int st_clock_fresh(const STClock *clock, double now);
int64_t st_clock_ticks(const STClock *clock);
/* Bar 1 of the current meter, in clock ticks (24 per quarter). 0 after Start/SPP.
   A meter change mid-run sets it to the switch point so bars count from there. */
int64_t st_clock_bar_origin(const STClock *clock);
void st_clock_set_bar_origin(STClock *clock, int64_t tick);
double st_clock_quarter_position(const STClock *clock, double now);
/* Host seconds of beat 1 (first pulse after the last Start); -1 before it or when stopped. */
double st_clock_start_host(const STClock *clock);
uint64_t st_clock_epoch(const STClock *clock);
/* 1 only immediately after an observed Start or SPP; clock alone is not a bar. */
int st_clock_position_known(const STClock *clock);
double st_clock_next_bar(const STClock *clock, double now, int beats_per_bar);
double st_clock_next_bar_signature(const STClock *clock, double now, int numerator, int denominator);
typedef struct {
    double beat;
    double length;
    uint8_t note;
    uint8_t velocity;
    uint8_t channel;
} STNote;
/* Section IDs follow the same order as the Audio Style writer. Notes are
   concatenated per section, with beats measured from that section's start.
   RHY1 (index 8) accepts a Normal Voice. RHY2 (9) is for drum/SFX kits. */
typedef struct { uint32_t section, bars, note_count; } STStylePattern;
size_t st_yamaha_rhythm_style(const STStylePattern *parts, size_t part_count,
                              const STNote *notes, size_t note_count, double bpm,
                              int numerator, int denominator, int msb, int lsb, int program,
                              uint8_t *output, size_t capacity);
/* Native Kronos SNG MIDI-song test export using an imported, supported SNG as
   the source of Program/effect settings. No vendor presets are embedded.
   Rebuilds directories, event offsets, 16 MIDI tracks and tempo/meter track.
   Does not render audio tracks or manufacture RPPR patterns. Hardware validation pending. */
typedef struct { char name[25]; uint32_t number; } STSongInfo;
size_t st_kronos_sng_songs(const uint8_t *bytes, size_t count, STSongInfo *songs, size_t capacity);
size_t st_kronos_sng_file(const uint8_t *source, size_t source_size, size_t template_song,
                          const STNote *notes, size_t count, double bpm, int numerator, int denominator,
                          const char *name, uint8_t *output, size_t capacity);
/* One new User Pattern per used MIDI channel, with native PEV1 events.
   RPPR-only song: the MIDI sequence stays empty, keys trigger the patterns.
   At most 99 bars, 100 user slots and keys C#2..C8 (MIDI 37..108).
   Preserves Program choices from the explicit template, normalizes used
   timbres to internal output and full key/velocity ranges. */
typedef struct { uint8_t first_pattern, first_key, mode, sync; } STPatternOptions;
size_t st_kronos_sng_patterns(const uint8_t *source, size_t source_size, size_t template_song,
                              const STNote *notes, size_t count, double bpm, int numerator, int denominator,
                              const char *name, const STPatternOptions *options,
                              uint8_t *output, size_t capacity);
/* Native audio-song test export. WAV files live beside the SNG in its _A
   directory. Each definition is one mono region on a distinct track.
   Paths are bounded SONG000/ATRACKnn/8.3 WAV names using Korg backslashes.
   No PCM is embedded here. Region end frame is inclusive. */
typedef struct {
    double beat;
    uint32_t frames, sample_rate;
    uint8_t track, pan;
    char name[25], path[81];
} STSongAudio;
size_t st_kronos_sng_audio(const uint8_t *source, size_t source_size, size_t template_song,
                           const STSongAudio *tracks, size_t count, double bpm,
                           int numerator, int denominator, const char *name,
                           uint8_t *output, size_t capacity);
typedef struct { uint8_t enabled, status, pattern, track, mode, sync; int8_t shift; } STRppr;
/* Edit an existing native assignment without relocating songs/audio references.
   Pattern numbers 0..99=User, 100..255=Preset. Missing User patterns rejected. */
int st_kronos_sng_rppr_get(const uint8_t *bytes, size_t count, size_t song, uint8_t key, STRppr *value);
int st_kronos_sng_rppr_set(uint8_t *bytes, size_t count, size_t song, uint8_t key, const STRppr *value);
/* Standard MIDI File type 0; size-query with output=NULL, capacity=0. */
size_t st_midi_file(const STNote *notes, size_t count, double bpm,
                    int numerator, int denominator, uint8_t *output, size_t capacity);
/* Chord following. Pitch classes are 0 (C) to 11 (B).
   st_chord_detect: recognises a chord from held notes; root of the chord,
   type 0 major,1 minor,2 dom7,3 maj7,4 m7,5 dim,6 aug,7 sus4,8 power,9 single.
   st_yamaha_chord_sysex: Yamaha chord message F0 43 7E 02 cr ct bn bt F7.
   st_master_transpose_sysex: XG master transpose F0 43 1n 4C 00 00 06 vv F7 or
   GM2 master coarse tuning F0 7F dd 04 04 ll mm F7; result in semitones.
   st_chord_shift: smallest move (-5...+6) from the file key to the chord root.
   All return 1 on success and 0 otherwise. */
int st_chord_detect(const int *notes, size_t count, int *root, int *type);
int st_yamaha_chord_sysex(const uint8_t *bytes, size_t count, int *root, int *type);
int st_master_transpose_sysex(const uint8_t *bytes, size_t count, int *semitones);
int st_chord_shift(int key, int root);
/* Source separation (vocals, drums, bass, other) with the Spleeter 4-stem
   U-Net weights (Deezer Research, MIT licence), downloaded by the user.
   st_stems_install: extracts model.index and model.data-00000-of-00001 from
   the original 4stems.tar.gz into an existing directory; 1 on success.
   st_stems_open: validates every tensor shape; NULL if the files are unusable.
   st_stems_begin: frames = stereo frames at 44.1 kHz. Production values are
   frame_length 4096, segment_frames 512, bins 1024. mode 0 mutes the band
   above the model bins exactly like Spleeter, mode 1 continues the top
   quarter band. Returns the segment count, 0 on invalid input.
   Process segments in order 0..count-1. st_stems_input_window names the
   original sample range a segment needs (start may be negative; supply zeros
   outside the file). st_stems_process writes finished samples into eight
   planar buffers (stem*2 + channel, stems vocals, drums, bass, other) and
   returns their count (>=0, may be 0) or -1 on error. */
typedef struct StageStems StageStems;
int st_stems_install(const char *archive_path, const char *directory);
StageStems *st_stems_open(const char *index_path, const char *data_path);
void st_stems_close(StageStems *stems);
int st_stems_begin(StageStems *stems, uint64_t frames, int frame_length, int segment_frames, int bins, int mode);
void st_stems_input_window(const StageStems *stems, int segment, int64_t *start, uint64_t *count);
uint64_t st_stems_output_capacity(const StageStems *stems);
int64_t st_stems_process(StageStems *stems, int segment, const float *left, const float *right,
                         float *const *output, uint64_t capacity, uint64_t *emitted_start);
#ifdef __cplusplus
}
#endif
#endif
