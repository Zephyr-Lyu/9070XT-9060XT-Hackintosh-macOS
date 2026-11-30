// RDNA4FB 0.0.7 (roadmap-4k160 B1): the EDID that macOS sees for the DP main display.
// IOGraphics flags EVERY mode of a display as "television" when its EDID carries a CEA-861 extension block with short video
// descriptors (IODisplayLib.c InstallCEA861EXT: addTVFlag). A television gets no physical size (72 dpi is assumed) and the plain
// resolution list instead of the scaled picker. The monitor here (EDID 1.4, DisplayPort) is not a television; its CEA block only
// lists compatibility timings this driver never offers. macOS therefore gets the BASE block alone: the extension count is set to 0
// and the checksum is fixed. Vendor, product, serial, name, physical size and the digital-input bit are untouched.
// The raw EDID stays cached and published for the kernel side (sink identity, DSC and DisplayID timings). Pure; host-tested.
#pragma once
#include <stdint.h>
#include <stddef.h>
// true = `out` holds a valid base-only EDID (also when the source already had no extensions). false = the source is not a sane
// EDID base block; the caller then serves the raw cache as before.
static inline bool rdna4_edid_base_only(const uint8_t *in, size_t length, uint8_t out[128]) {
	static const uint8_t header[8] = { 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00 };
	if (!in || !out || length < 128 || (length % 128)) return false;
	unsigned sum = 0;
	for (unsigned i = 0; i < 128; ++i) { if (i < 8 && in[i] != header[i]) return false; sum += in[i]; }
	if (sum & 0xffu) return false;                       // the source block must be intact
	if (in[18] != 1 || in[19] < 3) return false;        // EDID 1.3 / 1.4 only
	if (!(in[20] & 0x80u)) return false;                 // digital input only
	if (!in[21] || !in[22]) return false;                // a real physical size (cm), or the change has no purpose
	for (unsigned i = 0; i < 128; ++i) out[i] = in[i];
	out[126] = 0;
	sum = 0;
	for (unsigned i = 0; i < 127; ++i) sum += out[i];
	out[127] = static_cast<uint8_t>((0x100u - (sum & 0xffu)) & 0xffu);
	return true;
}

// RDNA4FB 0.0.9 (roadmap-4k160 B1): the physical size of the active image in millimetres, for IODisplayModeInformation
// (imageWidth / imageHeight: "physical width of active image if known, in millimeters, otherwise zero"). 0.0.8 left them zero,
// so CoreGraphics assumed 72 dpi (CGDisplayScreenSize 1355 x 762 mm for this 27 inch monitor). Source: the preferred detailed
// timing's image size when it agrees with the base block's size in centimetres (within one centimetre), otherwise the base
// block's value. false = unknown (the fields stay zero, exactly as before).
static inline bool rdna4_edid_image_mm(const uint8_t *e, size_t length, uint16_t *width, uint16_t *height) {
	if (!e || !width || !height || length < 128) return false;
	unsigned sum = 0;
	for (unsigned i = 0; i < 128; ++i) sum += e[i];
	if ((sum & 0xffu) || e[0] != 0x00 || e[1] != 0xff || e[7] != 0x00) return false;
	const unsigned cmW = e[21], cmH = e[22];
	if (!cmW || !cmH) return false;                              // projector / unknown size
	unsigned w = cmW * 10u, h = cmH * 10u;
	const uint8_t *d = e + 54;                                   // first descriptor = preferred detailed timing
	if (d[0] | d[1]) {
		const unsigned dw = d[12] | ((unsigned)(d[14] >> 4) << 8), dh = d[13] | ((unsigned)(d[14] & 15u) << 8);
		const unsigned ew = w > dw ? w - dw : dw - w, eh = h > dh ? h - dh : dh - h;
		if (dw && dh && ew <= 10u && eh <= 10u) { w = dw; h = dh; }
	}
	if (w < 100u || h < 60u || w > 3000u || h > 2000u) return false;   // 10 cm .. 3 m: anything else is not a desktop display's size
	*width = static_cast<uint16_t>(w); *height = static_cast<uint16_t>(h);
	return true;
}
