// Chuyển cây node của client (cls, name, props, part{color,size,pos,rot,...}, kids) sang XML .rbxmx
const MATERIALS = {
  plastic: 256, smoothplastic: 272, neon: 288, wood: 512, woodplanks: 528, marble: 784, basalt: 788, slate: 800, crackedlava: 804,
  concrete: 816, limestone: 820, granite: 832, pavement: 836, brick: 848, pebble: 864, cobblestone: 880, rock: 896, sandstone: 912,
  corrodedmetal: 1040, diamondplate: 1056, foil: 1072, metal: 1088, grass: 1280, leafygrass: 1284, sand: 1296, fabric: 1312, snow: 1328,
  mud: 1344, ground: 1360, asphalt: 1376, salt: 1392, ice: 1536, glacier: 1552, glass: 1568, forcefield: 1584, cardboard: 2304,
  carpet: 2305, ceramictiles: 2306, clayrooftiles: 2307, roofshingles: 2308, leather: 2309, plaster: 2310, rubber: 2311
};
const SERVICES = new Set(["Workspace", "Lighting", "Terrain", "Camera", "ReplicatedStorage", "ServerStorage", "ServerScriptService", "StarterPack",
  "StarterGui", "StarterPlayer", "Players", "SoundService", "Teams", "Sky", "Atmosphere", "BloomEffect", "SunRaysEffect", "ColorCorrectionEffect", "DepthOfFieldEffect"]);
const SCRIPTS = new Set(["Script", "LocalScript", "ModuleScript"]);

const esc = (s) => String(s ?? "").replace(/[\u0000-\u0008\u000B\u000C\u000E-\u001F]/g, "")
  .replace(/[<>&"']/g, (c) => ({ "<": "&lt;", ">": "&gt;", "&": "&amp;", '"': "&quot;", "'": "&apos;" }[c]));
const num = (v, d = 0) => { const n = Number(v); return Number.isFinite(n) ? n : d; };
const f = (v) => String(Math.round(num(v) * 1e5) / 1e5);

const mul = (a, b) => a.map((_, i) => [0, 1, 2].map((j) => a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j]));
function rotation(rx, ry, rz) {            // three.js Euler 'XYZ': R = Rx * Ry * Rz (độ)
  const [x, y, z] = [rx, ry, rz].map((d) => (num(d) * Math.PI) / 180), cs = Math.cos, sn = Math.sin;
  const Rx = [[1, 0, 0], [0, cs(x), -sn(x)], [0, sn(x), cs(x)]];
  const Ry = [[cs(y), 0, sn(y)], [0, 1, 0], [-sn(y), 0, cs(y)]];
  const Rz = [[cs(z), -sn(z), 0], [sn(z), cs(z), 0], [0, 0, 1]];
  return mul(mul(Rx, Ry), Rz);
}
const flatten = (nodes) => (Array.isArray(nodes) ? nodes : []).flatMap((n) => (n && (n.service || SERVICES.has(n.cls)) ? flatten(n.kids) : n ? [n] : []));

export function buildRbxmx(tree, { name = "Model" } = {}) {
  let refN = 0;
  const ref = () => "RBX" + (refN++).toString(16).toUpperCase().padStart(8, "0");

  function partProps(n, p, cls) {
    const shape = p.shape || "box";
    let size = [num(p.size?.[0], 4), num(p.size?.[1], 1), num(p.size?.[2], 2)];
    let R = rotation(p.rot?.[0], p.rot?.[1], p.rot?.[2]);
    if (shape === "cylinder") { R = mul(R, [[0, -1, 0], [1, 0, 0], [0, 0, 1]]); size = [size[1], size[0], size[2]]; } // trục xi lanh Roblox là X
    const col = Math.max(0, Math.min(0xffffff, Math.round(num(p.color, 0xa3a2a5))));
    const mat = MATERIALS[String(p.material || "plastic").toLowerCase().replace(/[^a-z]/g, "")] ?? 256;
    const pos = [num(p.pos?.[0]), num(p.pos?.[1]), num(p.pos?.[2])];
    let x = `<bool name="Anchored">${p.anchored !== false}</bool><bool name="CanCollide">${p.canCollide !== false}</bool>`;
    x += `<float name="Transparency">${f(Math.min(1, Math.max(0, num(p.transparency))))}</float>`;
    x += `<Color3uint8 name="Color3uint8">${(0xff000000 + col) >>> 0}</Color3uint8><token name="Material">${mat}</token>`;
    if (cls === "Part") x += `<token name="Shape">${shape === "sphere" ? 0 : shape === "cylinder" ? 2 : 1}</token>`;
    x += `<Vector3 name="size"><X>${f(size[0])}</X><Y>${f(size[1])}</Y><Z>${f(size[2])}</Z></Vector3>`;
    x += `<CoordinateFrame name="CFrame"><X>${f(pos[0])}</X><Y>${f(pos[1])}</Y><Z>${f(pos[2])}</Z>` +
      R.map((row, i) => row.map((v, j) => `<R${i}${j}>${f(v)}</R${i}${j}>`).join("")).join("") + `</CoordinateFrame>`;
    return x;
  }

  function inst(n) {
    const p = n.part && typeof n.part === "object" ? n.part : null;
    let cls = /^[A-Za-z]+$/.test(String(n.cls || "")) ? String(n.cls) : "Folder";
    if (p) cls = p.shape === "wedge" ? "WedgePart" : p.shape === "cornerwedge" ? "CornerWedgePart" : cls === "SpawnLocation" ? "SpawnLocation" : "Part";
    else if (!["Model", "Folder", ...SCRIPTS].includes(cls)) cls = "Folder";
    let props = `<string name="Name">${esc(n.name || cls)}</string>`;
    if (p) props += partProps(n, p, cls);
    if (SCRIPTS.has(cls)) props += `<ProtectedString name="Source">${esc(typeof n.props?.Source === "string" ? n.props.Source : "")}</ProtectedString>`;
    return `<Item class="${cls}" referent="${ref()}"><Properties>${props}</Properties>${flatten(n.kids).map(inst).join("")}</Item>`;
  }

  const roots = flatten(tree);
  if (!roots.length) throw new Error("Không có object nào để xuất (chỉ có service trống)");
  const top = roots.length === 1 && roots[0].cls === "Model" && !roots[0].part ? roots : [{ cls: "Model", name, kids: roots }];
  return `<?xml version="1.0" encoding="utf-8"?>\n<roblox xmlns:xmime="http://www.w3.org/2005/05/xmlmime" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="http://www.roblox.com/roblox.xsd" version="4"><Meta name="ExplicitAutoJoints">true</Meta>${top.map(inst).join("")}</roblox>`;
}
