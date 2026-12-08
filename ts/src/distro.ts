/** Small, immutable playground images: avoid cached partial HTTP responses.
 * The SDK accepts a caller-owned BlockDevice when running inline. */
export interface PlaygroundDisk {
    readonly size: number;
    readonly readOnly: true;
    read(off: number, views: Uint8Array[]): void;
    write(off: number, views: Uint8Array[]): never;
}

const MAX_IMAGE_BYTES = 32 * 1024 * 1024;

export function readonlyDisk(bytes: Uint8Array): PlaygroundDisk {
    if (!bytes.length || bytes.length > MAX_IMAGE_BYTES || bytes.length % 512 !== 0)
        throw new Error("Invalid playground disk size: " + bytes.length);
    return {
        size: bytes.length,
        readOnly: true,
        read(off, views) {
            // Validate the entire scatter request before writing any view.
            if (!Number.isSafeInteger(off) || off < 0 || off > bytes.length)
                throw new RangeError("Disk offset outside image");
            let end = off;
            for (const v of views) {
                if (v.length > bytes.length - end)
                    throw new RangeError("Disk read outside image");
                end += v.length;
            }
            for (const v of views) {
                v.set(bytes.subarray(off, off + v.length));
                off += v.length;
            }
        },
        write() { throw new Error("Read-only playground disk"); },
    };
}

export async function loadPlaygroundDisk(url: string): Promise<PlaygroundDisk> {
    // Neither request a range nor reuse a previously cached partial response.
    const response = await fetch(url, {cache: "no-store"});
    if (response.status !== 200 || response.headers.has("content-range") || !response.body) {
        await response.body?.cancel().catch(() => {});
        throw new Error("Expected a complete distro image: HTTP " + response.status);
    }
    const reader = response.body.getReader();
    const chunks: Uint8Array[] = [];
    let size = 0;
    try {
        for (;;) {
            const {done, value} = await reader.read();
            if (done) break;
            if (value.length > MAX_IMAGE_BYTES - size)
                throw new Error("Playground image exceeds 32 MiB limit");
            chunks.push(value);
            size += value.length;
        }
    } catch (e) {
        await reader.cancel().catch(() => {});
        throw e;
    } finally {
        reader.releaseLock();
    }
    const declared = response.headers.get("content-length");
    if (declared !== null && !response.headers.has("content-encoding") && Number(declared) !== size)
        throw new Error("Incomplete playground image");
    const bytes = new Uint8Array(size);
    let off = 0;
    for (const chunk of chunks) {
        bytes.set(chunk, off);
        off += chunk.length;
    }
    return readonlyDisk(bytes);
}
