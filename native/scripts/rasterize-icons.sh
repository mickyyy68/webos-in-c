#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)/assets/icons"
mkdir -p "$OUT_DIR"

render_svg() {
  local name="$1"
  local w="$2"
  local h="$3"
  local svg="$4"
  printf '%s' "$svg" | rsvg-convert -w "$w" -h "$h" -o "$OUT_DIR/${name}.png"
}

render_svg "livetv" 120 102 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 34" color="#ffffff">
  <rect x="6" y="10" width="28" height="17" rx="3.4" fill="none" stroke="currentColor" stroke-width="2.1"/>
  <path d="M14.5 4.2L20 10L25.5 4.2" fill="none" stroke="currentColor" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round"/>
  <path d="M13.5 30.8h13" fill="none" stroke="currentColor" stroke-width="2.1" stroke-linecap="round"/>
</svg>'

render_svg "prime" 216 90 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 72 30" color="#ffffff">
  <path d="M8 11.5c14.5 11 36.5 11.2 52.5 1.2" fill="none" stroke="currentColor" stroke-width="3.2" stroke-linecap="round"/>
  <path d="M54.5 8.8c3.6 0.2 6.8 1.2 8.4 3.1-0.8 2.8-2.2 5.6-4.7 7.6" fill="none" stroke="currentColor" stroke-width="3.0" stroke-linecap="round" stroke-linejoin="round"/>
</svg>'

render_svg "netflix" 112 168 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 28 42" color="#ffffff">
  <path d="M2 2h7.4v38H2z" fill="currentColor" fill-opacity="0.76"/>
  <path d="M18.6 2H26v38h-7.4z" fill="currentColor" fill-opacity="0.76"/>
  <path d="M2 2h7.4L26 40h-7.4z" fill="currentColor"/>
</svg>'

render_svg "disney" 232 108 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 116 54" color="#ffffff">
  <path d="M15 23.5C25.5 5.5 72 1.8 92.5 19" fill="none" stroke="currentColor" stroke-width="2.3" stroke-linecap="round"/>
  <text x="51" y="40" text-anchor="middle" font-family="Georgia, Times New Roman, serif" font-style="italic" font-size="24" font-weight="600" letter-spacing="0.36" fill="currentColor">Disney</text>
  <path d="M97 26.5v12M91 32.5h12" fill="none" stroke="currentColor" stroke-width="2.6" stroke-linecap="round"/>
</svg>'

render_svg "youtube" 162 114 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 54 38" color="#ffffff">
  <path fill="currentColor" fill-rule="evenodd" d="M12.5 2H41.5C47.8 2 52 6.1 52 12.4V25.6C52 31.9 47.8 36 41.5 36H12.5C6.2 36 2 31.9 2 25.6V12.4C2 6.1 6.2 2 12.5 2ZM22.2 12.2L35.4 19L22.2 25.8V12.2Z"/>
</svg>'

render_svg "mediaset" 176 82 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 30" color="#ffffff">
  <path d="M19 6.5c-6.8 0-12 3.8-12 8.5s5.2 8.5 12 8.5c8.4 0 17.6-17 26-17 6.8 0 12 3.8 12 8.5s-5.2 8.5-12 8.5c-8.4 0-17.6-17-26-17z" fill="none" stroke="currentColor" stroke-width="4.4" stroke-linecap="round" stroke-linejoin="round"/>
</svg>'

render_svg "raiplay" 220 90 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 110 45" color="#ffffff">
  <text x="55" y="31" text-anchor="middle" font-family="Helvetica Neue, Arial, sans-serif" font-size="25" fill="currentColor"><tspan font-weight="700" letter-spacing="-0.6">Rai</tspan><tspan font-weight="300" letter-spacing="0.2">Play</tspan></text>
</svg>'

render_svg "spotify" 144 144 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 48 48" color="#ffffff">
  <defs>
    <mask id="sp-cut">
      <rect width="48" height="48" fill="#ffffff"/>
      <path d="M12.8 18.8c7.4-2.2 15.8-1.7 22.4 1.6" fill="none" stroke="#000000" stroke-width="3.4" stroke-linecap="round"/>
      <path d="M14.6 25.4c6.1-1.8 13-1.4 18.5 1.3" fill="none" stroke="#000000" stroke-width="3.0" stroke-linecap="round"/>
      <path d="M16.2 31.6c4.8-1.3 10.3-1 14.6 1.1" fill="none" stroke="#000000" stroke-width="2.6" stroke-linecap="round"/>
    </mask>
  </defs>
  <circle cx="24" cy="24" r="21" fill="currentColor" mask="url(#sp-cut)"/>
</svg>'

render_svg "gamepad" 64 64 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" color="#ffffff">
  <path d="M6.5 7.5h11a4.2 4.2 0 0 1 4.1 3.5l.8 4.8a2.5 2.5 0 0 1-4.3 2.1l-2.3-2.4H8.2l-2.3 2.4a2.5 2.5 0 0 1-4.3-2.1l.8-4.8a4.2 4.2 0 0 1 4.1-3.5z" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linejoin="round"/>
  <path d="M6.8 11.5h3.4M8.5 9.8v3.4" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round"/>
  <circle cx="15.3" cy="10.8" r="0.9" fill="currentColor"/>
  <circle cx="17.2" cy="12.5" r="0.9" fill="currentColor"/>
</svg>'

render_svg "plug" 64 64 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" color="#ffffff">
  <path d="M8 4h8v5a4 4 0 0 1-4 4 4 4 0 0 1-4-4V4z" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linejoin="round"/>
  <path d="M10 4V2.2M14 4V2.2M12 13v7.5" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"/>
</svg>'

render_svg "grid" 64 64 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" color="#ffffff">
  <rect x="4" y="4" width="6.5" height="6.5" rx="1.4" fill="none" stroke="currentColor" stroke-width="1.6"/>
  <rect x="13.5" y="4" width="6.5" height="6.5" rx="1.4" fill="none" stroke="currentColor" stroke-width="1.6"/>
  <rect x="4" y="13.5" width="6.5" height="6.5" rx="1.4" fill="none" stroke="currentColor" stroke-width="1.6"/>
  <rect x="13.5" y="13.5" width="6.5" height="6.5" rx="1.4" fill="none" stroke="currentColor" stroke-width="1.6"/>
</svg>'

render_svg "gear" 64 64 '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" color="#ffffff">
  <circle cx="12" cy="12" r="3.2" fill="none" stroke="currentColor" stroke-width="1.6"/>
  <path d="M12 2.8v2.6M12 18.6v2.6M2.8 12h2.6M18.6 12h2.6M5.5 5.5l1.9 1.9M16.6 16.6l1.9 1.9M5.5 18.5l1.9-1.9M16.6 7.4l1.9-1.9" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"/>
</svg>'

ls -lh "$OUT_DIR"
