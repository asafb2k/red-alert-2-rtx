// ============================================================================
// Red Alert 2: RTX — 100% From-Scratch Procedural Cameo Icon Renderer
// Generates crisp, 4K-scalable SVG DataURLs for every Allied & Soviet unit
// and building in the RA2 tactical command sidebar. Zero external image files!
// ============================================================================

import { ALL_BUILDING_IDS, ALL_UNIT_IDS, FACTION_PALETTES, getEntityDef } from '../shared/catalog';
import type { EntityTypeId, Faction } from '../shared/types';

const iconCache = new Map<EntityTypeId, string>();

function renderSilhouette(id: EntityTypeId, primary: string, accent: string): string {
  switch (id) {
    // ---- ALLIED UNITS ----
    case 'gi':
      return `
        <path d="M18 82 Q64 72 110 82 L110 92 L18 92 Z" fill="#9a8866" stroke="#473c2a" stroke-width="2"/>
        <ellipse cx="38" cy="83" rx="14" ry="6" fill="#b39f78" stroke="#534631" stroke-width="1.5"/>
        <ellipse cx="64" cy="81" rx="15" ry="6" fill="#bfa980" stroke="#534631" stroke-width="1.5"/>
        <ellipse cx="90" cy="83" rx="14" ry="6" fill="#b39f78" stroke="#534631" stroke-width="1.5"/>
        <rect x="52" y="42" width="24" height="34" rx="5" fill="${primary}" stroke="#d8e7ff" stroke-width="1.5"/>
        <rect x="44" y="44" width="10" height="14" rx="3" fill="#b8c9e0"/>
        <rect x="74" y="44" width="10" height="14" rx="3" fill="#b8c9e0"/>
        <circle cx="64" cy="29" r="11" fill="#d8b59a"/>
        <path d="M51 28 Q64 12 77 28 Z" fill="${primary}" stroke="#dbe9ff" stroke-width="1.5"/>
        <rect x="57" y="27" width="14" height="4.5" rx="2" fill="#4de8ff"/>
        <rect x="58" y="54" width="44" height="7" rx="2" fill="#2b3340" stroke="#9db2cc" stroke-width="1.2"/>
        <rect x="98" y="56" width="16" height="3.5" fill="#d5e2f2"/>
      `;

    case 'grizzly':
      return `
        <rect x="20" y="64" width="84" height="16" rx="7" fill="#1b2028" stroke="#64748b" stroke-width="2"/>
        <circle cx="31" cy="72" r="5" fill="#475569"/>
        <circle cx="48" cy="72" r="5" fill="#475569"/>
        <circle cx="65" cy="72" r="5" fill="#475569"/>
        <circle cx="82" cy="72" r="5" fill="#475569"/>
        <circle cx="95" cy="72" r="5" fill="#475569"/>
        <polygon points="22,64 30,48 94,48 106,62 102,66 22,66" fill="#b8c6d8" stroke="#e2ecf8" stroke-width="1.5"/>
        <polygon points="32,51 92,51 98,58 28,58" fill="${primary}"/>
        <polygon points="40,48 48,32 78,32 86,48" fill="${primary}" stroke="#dce9ff" stroke-width="1.5"/>
        <rect x="82" y="37" width="38" height="5.5" rx="1.5" fill="#334155" stroke="#cbd5e1" stroke-width="1"/>
        <rect x="92" y="35.5" width="10" height="8.5" rx="1.5" fill="#94a3b8"/>
        <circle cx="101" cy="56" r="2.8" fill="#fff7cc"/>
      `;

    case 'prism_tank':
      return `
        <line x1="78" y1="30" x2="124" y2="16" stroke="${accent}" stroke-width="4" opacity="0.9"/>
        <line x1="78" y1="30" x2="124" y2="16" stroke="#ffffff" stroke-width="1.8"/>
        <rect x="20" y="66" width="84" height="14" rx="6" fill="#1b2028" stroke="#64748b" stroke-width="2"/>
        <polygon points="22,66 32,50 96,50 106,64" fill="#c7d4e4" stroke="#eef6ff" stroke-width="1.5"/>
        <rect x="34" y="54" width="58" height="7" fill="${primary}"/>
        <rect x="52" y="40" width="22" height="12" rx="2" fill="${primary}" stroke="#dbeafe" stroke-width="1.2"/>
        <polygon points="46,18 60,14 70,42 56,46" fill="#f8fafc" stroke="${primary}" stroke-width="2"/>
        <polygon points="72,20 84,30 72,40 64,30" fill="${accent}" stroke="#ffffff" stroke-width="1.5"/>
        <circle cx="74" cy="30" r="11" fill="${accent}" opacity="0.28"/>
      `;

    case 'chrono_miner':
      return `
        <rect x="24" y="66" width="80" height="15" rx="6" fill="#1b2028" stroke="#64748b" stroke-width="2"/>
        <rect x="24" y="42" width="44" height="24" rx="3" fill="#475569" stroke="#cbd5e1" stroke-width="1.5"/>
        <polygon points="28,42 36,30 58,30 64,42" fill="#facc15" stroke="#fef08a" stroke-width="1.5"/>
        <rect x="64" y="38" width="32" height="28" rx="4" fill="${primary}" stroke="#dbeafe" stroke-width="1.5"/>
        <rect x="78" y="44" width="16" height="10" rx="2" fill="#0f2942" stroke="#7dd3fc" stroke-width="1.2"/>
        <polygon points="96,52 114,62 110,76 94,72" fill="#eab308" stroke="#fef08a" stroke-width="1.5"/>
        <circle cx="52" cy="54" r="9" fill="#38bdf8" stroke="#e0f2fe" stroke-width="2"/>
        <circle cx="76" cy="28" r="7" fill="#38bdf8" stroke="#ffffff" stroke-width="1.5"/>
      `;

    case 'harrier':
      return `
        <polygon points="108,48 76,38 36,38 22,44 22,52 36,58 76,58" fill="#cbd5e1" stroke="#f8fafc" stroke-width="1.5"/>
        <polygon points="108,48 86,43 86,53" fill="${primary}"/>
        <polygon points="72,40 34,14 26,18 46,42" fill="#e2e8f0" stroke="${primary}" stroke-width="2"/>
        <polygon points="72,56 34,82 26,78 46,54" fill="#e2e8f0" stroke="${primary}" stroke-width="2"/>
        <ellipse cx="78" cy="48" rx="11" ry="5" fill="#0c2a44" stroke="#7dd3fc" stroke-width="1.2"/>
        <polygon points="22,42 6,45 22,48" fill="#fb923c"/>
        <polygon points="22,48 6,51 22,54" fill="#fb923c"/>
        <line x1="48" y1="24" x2="68" y2="24" stroke="#f8fafc" stroke-width="2.5"/>
        <line x1="48" y1="72" x2="68" y2="72" stroke="#f8fafc" stroke-width="2.5"/>
      `;

    // ---- SOVIET UNITS ----
    case 'conscript':
      return `
        <polygon points="44,86 52,44 76,44 84,86" fill="#6b5344" stroke="#a88c7a" stroke-width="1.5"/>
        <rect x="46" y="44" width="11" height="11" rx="2" fill="${primary}"/>
        <rect x="71" y="44" width="11" height="11" rx="2" fill="${primary}"/>
        <circle cx="64" cy="31" r="10.5" fill="#d9b499"/>
        <rect x="52" y="16" width="24" height="14" rx="4" fill="#5c473b" stroke="#9c8272" stroke-width="1.5"/>
        <polygon points="64,19 66,24 61,21 67,21 62,24" fill="${primary}"/>
        <rect x="56" y="54" width="38" height="6.5" rx="2" fill="#8b5a2b" stroke="#222" stroke-width="1"/>
        <rect x="92" y="55.5" width="22" height="3.5" fill="#334155"/>
      `;

    case 'rhino':
      return `
        <rect x="18" y="63" width="88" height="18" rx="7" fill="#181a20" stroke="#64748b" stroke-width="2"/>
        <polygon points="20,63 28,45 96,45 106,63" fill="#525b68" stroke="#94a3b8" stroke-width="1.5"/>
        <polygon points="74,47 96,47 104,61 74,61" fill="${primary}"/>
        <rect x="22" y="40" width="14" height="9" rx="3" fill="${primary}" stroke="#fca5a5" stroke-width="1"/>
        <polygon points="38,46 46,28 82,28 88,46" fill="${primary}" stroke="#fecaca" stroke-width="1.6"/>
        <rect x="84" y="33" width="38" height="7" rx="1.5" fill="#1e293b" stroke="#94a3b8" stroke-width="1.2"/>
        <rect x="94" y="31" width="10" height="11" rx="1.5" fill="#475569"/>
      `;

    case 'apocalypse':
      return `
        <rect x="14" y="66" width="42" height="16" rx="6" fill="#12141a" stroke="#64748b" stroke-width="2"/>
        <rect x="66" y="66" width="42" height="16" rx="6" fill="#12141a" stroke="#64748b" stroke-width="2"/>
        <polygon points="16,66 24,44 98,44 108,66" fill="#47515e" stroke="#94a3b8" stroke-width="1.6"/>
        <rect x="26" y="48" width="74" height="10" fill="${primary}"/>
        <rect x="84" y="50" width="14" height="4" rx="1" fill="#ff3b30"/>
        <polygon points="34,44 42,24 84,24 90,44" fill="${primary}" stroke="#fecaca" stroke-width="1.8"/>
        <rect x="30" y="16" width="22" height="14" rx="2" fill="#1f2937" stroke="#f59e0b" stroke-width="1.5"/>
        <rect x="86" y="27" width="38" height="5.5" rx="1.5" fill="#1e293b" stroke="#cbd5e1" stroke-width="1"/>
        <rect x="86" y="35" width="38" height="5.5" rx="1.5" fill="#1e293b" stroke="#cbd5e1" stroke-width="1"/>
      `;

    case 'war_miner':
      return `
        <rect x="20" y="66" width="84" height="16" rx="6" fill="#181a20" stroke="#64748b" stroke-width="2"/>
        <rect x="22" y="42" width="44" height="24" rx="3" fill="#47515e" stroke="#94a3b8" stroke-width="1.5"/>
        <polygon points="26,42 36,30 58,30 62,42" fill="#facc15" stroke="#fef08a" stroke-width="1.5"/>
        <rect x="64" y="38" width="32" height="28" rx="4" fill="${primary}" stroke="#fecaca" stroke-width="1.5"/>
        <rect x="80" y="45" width="14" height="6" fill="#ff3b30"/>
        <polygon points="96,50 116,62 112,78 94,72" fill="#334155" stroke="#facc15" stroke-width="1.8"/>
        <rect x="66" y="25" width="20" height="13" rx="3" fill="#1e293b" stroke="#94a3b8" stroke-width="1.4"/>
        <rect x="84" y="29" width="24" height="4.5" fill="#cbd5e1"/>
      `;

    case 'kirov':
      return `
        <polygon points="12,26 36,36 36,60 12,70 22,48" fill="${primary}" stroke="#fecaca" stroke-width="1.5"/>
        <ellipse cx="64" cy="44" rx="46" ry="22" fill="${primary}" stroke="#fca5a5" stroke-width="2"/>
        <path d="M84,26 Q110,44 84,62 L94,58 Q112,44 94,30 Z" fill="#facc15"/>
        <line x1="48" y1="23" x2="48" y2="65" stroke="#475569" stroke-width="3"/>
        <line x1="72" y1="23" x2="72" y2="65" stroke="#475569" stroke-width="3"/>
        <circle cx="92" cy="40" r="3.5" fill="#ff3b30" stroke="#fff" stroke-width="1"/>
        <rect x="46" y="64" width="38" height="14" rx="4" fill="#1f2937" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="74" y="67" width="8" height="6" rx="1" fill="#ff3b30"/>
        <rect x="34" y="67" width="10" height="8" rx="2" fill="#64748b"/>
      `;

    // ---- ALLIED BUILDINGS ----
    case 'allied_conyard':
      return `
        <rect x="16" y="56" width="96" height="26" rx="3" fill="#64748b" stroke="#cbd5e1" stroke-width="1.5"/>
        <rect x="22" y="36" width="46" height="36" fill="#cbd5e1" stroke="#f8fafc" stroke-width="1.5"/>
        <rect x="20" y="30" width="50" height="10" fill="${primary}"/>
        <rect x="74" y="48" width="32" height="24" fill="#1e3a5f" stroke="#38bdf8" stroke-width="1.5"/>
        <line x1="86" y1="54" x2="86" y2="20" stroke="#334155" stroke-width="6"/>
        <line x1="86" y1="22" x2="46" y2="16" stroke="#facc15" stroke-width="5"/>
        <line x1="52" y1="18" x2="52" y2="34" stroke="#cbd5e1" stroke-width="2"/>
        <circle cx="32" cy="22" r="6" fill="#e2e8f0" stroke="${primary}" stroke-width="2"/>
      `;

    case 'allied_power':
      return `
        <rect x="22" y="62" width="84" height="20" rx="3" fill="#64748b" stroke="#cbd5e1" stroke-width="1.5"/>
        <rect x="28" y="42" width="72" height="26" fill="#cbd5e1" stroke="#f8fafc" stroke-width="1.5"/>
        <rect x="26" y="38" width="76" height="8" fill="${primary}"/>
        <ellipse cx="46" cy="38" rx="14" ry="12" fill="#e2e8f0" stroke="${primary}" stroke-width="1.8"/>
        <ellipse cx="82" cy="38" rx="14" ry="12" fill="#e2e8f0" stroke="${primary}" stroke-width="1.8"/>
        <rect x="54" y="44" width="20" height="28" rx="6" fill="#38bdf8" stroke="#e0f2fe" stroke-width="2"/>
        <line x1="52" y1="54" x2="76" y2="54" stroke="#1e293b" stroke-width="3"/>
        <line x1="52" y1="62" x2="76" y2="62" stroke="#1e293b" stroke-width="3"/>
      `;

    case 'allied_refinery':
      return `
        <rect x="16" y="60" width="96" height="22" rx="3" fill="#64748b" stroke="#cbd5e1" stroke-width="1.5"/>
        <rect x="22" y="34" width="54" height="36" fill="#cbd5e1" stroke="#f8fafc" stroke-width="1.5"/>
        <rect x="20" y="30" width="58" height="8" fill="${primary}"/>
        <rect x="28" y="12" width="11" height="22" fill="#334155" stroke="#94a3b8" stroke-width="1.2"/>
        <rect x="45" y="8" width="11" height="26" fill="#334155" stroke="#94a3b8" stroke-width="1.2"/>
        <circle cx="33.5" cy="12" r="4" fill="#fb923c"/>
        <circle cx="50.5" cy="8" r="4" fill="#fb923c"/>
        <rect x="80" y="44" width="28" height="28" rx="3" fill="#475569" stroke="#e2e8f0" stroke-width="1.5"/>
        <ellipse cx="94" cy="44" rx="12" ry="7" fill="#facc15" stroke="#fef08a" stroke-width="1.5"/>
      `;

    case 'allied_barracks':
      return `
        <rect x="20" y="64" width="88" height="18" rx="3" fill="#64748b" stroke="#cbd5e1" stroke-width="1.5"/>
        <rect x="26" y="38" width="56" height="32" fill="#cbd5e1" stroke="#f8fafc" stroke-width="1.5"/>
        <polygon points="22,40 54,24 86,40" fill="${primary}" stroke="#dbeafe" stroke-width="1.5"/>
        <rect x="44" y="52" width="20" height="20" fill="#fef08a" stroke="#334155" stroke-width="2"/>
        <rect x="82" y="24" width="20" height="48" fill="#cbd5e1" stroke="#f8fafc" stroke-width="1.5"/>
        <rect x="80" y="20" width="24" height="8" fill="${primary}"/>
        <rect x="85" y="30" width="14" height="7" fill="#0c2a44" stroke="#7dd3fc" stroke-width="1"/>
      `;

    case 'allied_warfactory':
      return `
        <rect x="14" y="62" width="100" height="20" rx="3" fill="#64748b" stroke="#cbd5e1" stroke-width="1.5"/>
        <polygon points="18,64 26,30 102,30 110,64" fill="#cbd5e1" stroke="#f8fafc" stroke-width="1.5"/>
        <rect x="24" y="24" width="80" height="10" fill="${primary}"/>
        <rect x="42" y="44" width="44" height="26" fill="#0f2942" stroke="#38bdf8" stroke-width="2"/>
        <line x1="42" y1="68" x2="86" y2="68" stroke="#facc15" stroke-width="4"/>
        <rect x="30" y="14" width="8" height="14" fill="#334155"/>
        <circle cx="94" cy="18" r="7" fill="#e2e8f0" stroke="${primary}" stroke-width="2"/>
      `;

    case 'prism_tower':
      return `
        <circle cx="64" cy="24" r="20" fill="${accent}" opacity="0.28"/>
        <line x1="64" y1="24" x2="114" y2="10" stroke="${accent}" stroke-width="4"/>
        <line x1="64" y1="24" x2="114" y2="10" stroke="#ffffff" stroke-width="1.8"/>
        <rect x="32" y="70" width="64" height="14" rx="3" fill="#64748b" stroke="#cbd5e1" stroke-width="1.5"/>
        <polygon points="44,72 54,36 74,36 84,72" fill="#e2e8f0" stroke="${primary}" stroke-width="2"/>
        <rect x="48" y="56" width="32" height="5" fill="${accent}"/>
        <rect x="52" y="45" width="24" height="4.5" fill="${accent}"/>
        <polygon points="64,10 76,24 64,38 52,24" fill="${accent}" stroke="#ffffff" stroke-width="2"/>
      `;

    case 'chronosphere':
      return `
        <rect x="16" y="62" width="96" height="20" rx="3" fill="#64748b" stroke="#cbd5e1" stroke-width="1.5"/>
        <rect x="22" y="50" width="84" height="18" fill="${primary}" stroke="#dbeafe" stroke-width="1.5"/>
        <circle cx="44" cy="40" r="18" fill="#38bdf8" stroke="#e0f2fe" stroke-width="2.2"/>
        <circle cx="84" cy="40" r="18" fill="#38bdf8" stroke="#e0f2fe" stroke-width="2.2"/>
        <path d="M44,24 Q64,10 84,24" fill="none" stroke="#ffffff" stroke-width="2.5"/>
        <ellipse cx="44" cy="42" rx="20" ry="6" fill="none" stroke="#e2e8f0" stroke-width="2.2"/>
        <ellipse cx="84" cy="42" rx="20" ry="6" fill="none" stroke="#e2e8f0" stroke-width="2.2"/>
        <circle cx="64" cy="18" r="6" fill="#e0f2fe"/>
      `;

    // ---- SOVIET BUILDINGS ----
    case 'soviet_conyard':
      return `
        <rect x="16" y="56" width="96" height="26" rx="3" fill="#475569" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="22" y="34" width="48" height="38" fill="#525b68" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="20" y="28" width="52" height="10" fill="${primary}"/>
        <rect x="74" y="48" width="32" height="24" fill="#3b1d14" stroke="#fb923c" stroke-width="1.5"/>
        <line x1="88" y1="54" x2="88" y2="18" stroke="#1e293b" stroke-width="7"/>
        <line x1="88" y1="20" x2="46" y2="16" stroke="#334155" stroke-width="6"/>
        <line x1="52" y1="18" x2="52" y2="34" stroke="#facc15" stroke-width="2.5"/>
        <rect x="28" y="14" width="10" height="16" fill="#1e293b"/>
      `;

    case 'tesla_reactor':
      return `
        <rect x="22" y="64" width="84" height="18" rx="3" fill="#475569" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="28" y="40" width="16" height="30" fill="${primary}" stroke="#fecaca" stroke-width="1.2"/>
        <rect x="84" y="40" width="16" height="30" fill="${primary}" stroke="#fecaca" stroke-width="1.2"/>
        <rect x="46" y="24" width="36" height="46" rx="6" fill="${accent}" stroke="#e0f2fe" stroke-width="2"/>
        <rect x="42" y="34" width="44" height="6" rx="2" fill="#d97736" stroke="#fde68a" stroke-width="1"/>
        <rect x="42" y="46" width="44" height="6" rx="2" fill="#d97736" stroke="#fde68a" stroke-width="1"/>
        <rect x="42" y="58" width="44" height="6" rx="2" fill="#d97736" stroke="#fde68a" stroke-width="1"/>
        <circle cx="64" cy="18" r="8" fill="${accent}" stroke="#ffffff" stroke-width="1.8"/>
      `;

    case 'soviet_refinery':
      return `
        <rect x="16" y="60" width="96" height="22" rx="3" fill="#475569" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="22" y="34" width="54" height="36" fill="#525b68" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="20" y="28" width="58" height="10" fill="${primary}"/>
        <rect x="28" y="10" width="12" height="22" fill="#1e293b" stroke="#64748b" stroke-width="1.2"/>
        <rect x="46" y="8" width="12" height="24" fill="#1e293b" stroke="#64748b" stroke-width="1.2"/>
        <circle cx="34" cy="10" r="4.5" fill="#f97316"/>
        <circle cx="52" cy="8" r="4.5" fill="#f97316"/>
        <rect x="80" y="44" width="28" height="28" rx="3" fill="#334155" stroke="#94a3b8" stroke-width="1.5"/>
        <ellipse cx="94" cy="44" rx="12" ry="7" fill="#facc15" stroke="#fef08a" stroke-width="1.5"/>
      `;

    case 'soviet_barracks':
      return `
        <rect x="20" y="64" width="88" height="18" rx="3" fill="#475569" stroke="#94a3b8" stroke-width="1.5"/>
        <path d="M26,70 L26,46 Q64,10 102,46 L102,70 Z" fill="${primary}" stroke="#fecaca" stroke-width="1.8"/>
        <rect x="48" y="52" width="32" height="20" fill="#1e293b" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="56" y="57" width="16" height="14" fill="#fb923c"/>
        <polygon points="64,14 68,26 57,19 71,19 60,26" fill="#fde047"/>
      `;

    case 'soviet_warfactory':
      return `
        <rect x="14" y="62" width="100" height="20" rx="3" fill="#475569" stroke="#94a3b8" stroke-width="1.5"/>
        <polygon points="18,64 26,30 102,30 110,64" fill="#525b68" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="24" y="24" width="80" height="10" fill="${primary}"/>
        <rect x="42" y="44" width="44" height="26" fill="#2a120a" stroke="#fb923c" stroke-width="2"/>
        <line x1="42" y1="68" x2="86" y2="68" stroke="#facc15" stroke-width="4"/>
        <rect x="26" y="10" width="10" height="18" fill="#1e293b"/>
        <rect x="92" y="10" width="10" height="18" fill="#1e293b"/>
        <circle cx="31" cy="10" r="4" fill="#f97316"/>
        <circle cx="97" cy="10" r="4" fill="#f97316"/>
      `;

    case 'tesla_coil':
      return `
        <circle cx="64" cy="22" r="20" fill="${accent}" opacity="0.3"/>
        <polyline points="64,22 86,16 96,26 116,14" fill="none" stroke="${accent}" stroke-width="3.2"/>
        <polyline points="64,22 40,14 28,24 14,12" fill="none" stroke="${accent}" stroke-width="2.4"/>
        <rect x="32" y="70" width="64" height="14" rx="3" fill="#475569" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="44" y="60" width="40" height="12" fill="${primary}" stroke="#fecaca" stroke-width="1.4"/>
        <polygon points="56,62 60,26 68,26 72,62" fill="#1e293b" stroke="#94a3b8" stroke-width="1.2"/>
        <rect x="44" y="50" width="40" height="6" rx="2" fill="#d97736" stroke="#fde68a" stroke-width="1.2"/>
        <rect x="48" y="40" width="32" height="5.5" rx="2" fill="#d97736" stroke="#fde68a" stroke-width="1.2"/>
        <rect x="52" y="31" width="24" height="5" rx="2" fill="#d97736" stroke="#fde68a" stroke-width="1.2"/>
        <circle cx="64" cy="22" r="11" fill="${accent}" stroke="#ffffff" stroke-width="2"/>
      `;

    case 'nuclear_silo':
      return `
        <rect x="16" y="60" width="96" height="24" rx="3" fill="#475569" stroke="#94a3b8" stroke-width="1.5"/>
        <rect x="24" y="52" width="80" height="14" fill="#334155" stroke="#94a3b8" stroke-width="1.5"/>
        <polygon points="28,54 46,42 46,56" fill="${primary}" stroke="#fecaca" stroke-width="1.2"/>
        <polygon points="100,54 82,42 82,56" fill="${primary}" stroke="#fecaca" stroke-width="1.2"/>
        <rect x="52" y="28" width="24" height="30" fill="#e2e8f0" stroke="#94a3b8" stroke-width="1.5"/>
        <polygon points="52,28 64,8 76,28" fill="${primary}" stroke="#fecaca" stroke-width="1.5"/>
        <rect x="52" y="38" width="24" height="6" fill="#facc15"/>
        <circle cx="24" cy="48" r="5" fill="#f59e0b"/>
        <circle cx="104" cy="48" r="5" fill="#f59e0b"/>
      `;
  }
}

function getFactionTheme(faction: Faction): {
  bgTop: string;
  bgBottom: string;
  glow: string;
  primary: string;
  accent: string;
} {
  const palette = FACTION_PALETTES[faction];
  if (faction === 'allies') {
    return {
      bgTop: '#0b192e',
      bgBottom: '#132a4a',
      glow: '#297af5',
      primary: palette.hexPrimary,
      accent: palette.hexAccent,
    };
  }
  return {
    bgTop: '#240b0e',
    bgBottom: '#3e1216',
    glow: '#e02929',
    primary: palette.hexPrimary,
    accent: palette.hexAccent,
  };
}

/** Returns raw crisp SVG markup for an entity cameo icon */
export function renderEntityIconSVG(id: EntityTypeId): string {
  const def = getEntityDef(id);
  const theme = getFactionTheme(def.faction);
  const silhouette = renderSilhouette(id, theme.primary, theme.accent);

  return [
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 96" width="128" height="96">`,
    `<defs>`,
    `<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">`,
    `<stop offset="0%" stop-color="${theme.bgTop}"/>`,
    `<stop offset="100%" stop-color="${theme.bgBottom}"/>`,
    `</linearGradient>`,
    `<radialGradient id="spot" cx="50%" cy="44%" r="55%">`,
    `<stop offset="0%" stop-color="${theme.glow}" stop-opacity="0.45"/>`,
    `<stop offset="100%" stop-color="${theme.bgTop}" stop-opacity="0"/>`,
    `</radialGradient>`,
    `</defs>`,
    `<rect x="0" y="0" width="128" height="96" fill="url(#bg)"/>`,
    `<rect x="0" y="0" width="128" height="96" fill="url(#spot)"/>`,
    // Tactical blueprint grid lines
    `<g stroke="${theme.primary}" stroke-opacity="0.16" stroke-width="1">`,
    `<line x1="0" y1="24" x2="128" y2="24"/><line x1="0" y1="48" x2="128" y2="48"/><line x1="0" y1="72" x2="128" y2="72"/>`,
    `<line x1="32" y1="0" x2="32" y2="96"/><line x1="64" y1="0" x2="64" y2="96"/><line x1="96" y1="0" x2="96" y2="96"/>`,
    `</g>`,
    // Bespoke procedural military silhouette
    `<g>${silhouette}</g>`,
    // Crisp metallic military cameo frame + corner reticles
    `<rect x="2" y="2" width="124" height="92" rx="4" fill="none" stroke="#94a3b8" stroke-opacity="0.55" stroke-width="2"/>`,
    `<path d="M8,16 L8,8 L16,8 M112,8 L120,8 L120,16 M8,80 L8,88 L16,88 M112,88 L120,88 L120,80" fill="none" stroke="${theme.accent}" stroke-width="2"/>`,
    `</svg>`,
  ].join('');
}

/**
 * Returns a cached 4K-scalable SVG DataURL (`data:image/svg+xml;charset=utf-8,...`)
 * for the specified unit or building cameo icon. Zero external files required.
 */
export function renderEntityIcon(id: EntityTypeId): string {
  let cached = iconCache.get(id);
  if (!cached) {
    const svg = renderEntityIconSVG(id);
    cached = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
    iconCache.set(id, cached);
  }
  return cached;
}

/** Pre-renders and returns a full map of all 24 unit & building cameo DataURLs */
export function preloadAllIcons(): Record<EntityTypeId, string> {
  const result = {} as Record<EntityTypeId, string>;
  for (const id of ALL_UNIT_IDS) {
    result[id] = renderEntityIcon(id);
  }
  for (const id of ALL_BUILDING_IDS) {
    result[id] = renderEntityIcon(id);
  }
  return result;
}
