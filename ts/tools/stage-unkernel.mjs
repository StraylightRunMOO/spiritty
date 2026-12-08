import { cp, mkdir, readFile, writeFile } from "node:fs/promises";
import { resolve, dirname } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const [charade, version, sdkPath] = process.argv.slice(2);
if (!charade || !version || !sdkPath) throw new Error("expected Charade checkout, SDK version and isolated SDK path");
const ts = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const root = resolve(ts, "..");
const pkg = resolve(sdkPath);
const meta = JSON.parse(await readFile(resolve(pkg, "package.json"), "utf8"));
if (meta.version !== version) throw new Error("Unexpected SDK version: " + meta.version);
const { fetchDistro } = await import(pathToFileURL(resolve(pkg, "dist/node.mjs")).href);
const pub = resolve(ts, "public");
await mkdir(resolve(pub, "distros"), { recursive: true });
await mkdir(resolve(pub, "notices"), { recursive: true });
await cp(resolve(pkg, "dist"), resolve(pub, "unkernel"), { recursive: true });
await cp(await fetchDistro("alpine"), resolve(pub, "distros/alpine.erofs"));
for (const file of ["LICENSE", "LICENSE-MIT", "THIRD-PARTY.md"]) {
    await cp(resolve(pkg, file), resolve(pub, "notices", "unkernel-" + file));
}
await cp(resolve(charade, "LICENSE"), resolve(pub, "notices/charade-LICENSE"));
await cp(resolve(root, "LICENSE"), resolve(pub, "notices/escapade-LICENSE"));
await cp(resolve(root, "assets/fonts/OFL.txt"), resolve(pub, "notices/ObelMono-OFL.txt"));
await writeFile(resolve(pub, "notices/index.html"), `<!doctype html><meta charset="utf-8"><title>Distribution notices</title>
<h1>Playground distribution notices (staging)</h1>
<ul><li><a href="unkernel-LICENSE">unkernel kernel license</a> · <a href="unkernel-LICENSE-MIT">SDK license</a> · <a href="unkernel-THIRD-PARTY.md">third-party notices</a></li>
<li><a href="https://github.com/pithings/unkernel/tree/v${version}">Pinned unkernel source and build instructions</a></li>
<li><a href="https://github.com/pithings/unkernel/releases/tag/v${version}">Pinned Alpine image release</a></li>
<li><a href="charade-LICENSE">Charade license</a> · <a href="https://github.com/StraylightRunMOO/charade/tree/a5ca70cf9ad4772804f97db5ac5104bd52efe217">Charade source</a></li>
<li><a href="escapade-LICENSE">ESCapade license</a> · <a href="ObelMono-OFL.txt">ObelMono license</a></li></ul>
<p>Public redistribution is gated on corresponding-source and third-party license review, including the static cross-toolchain runtime and distro packages.</p>`);
