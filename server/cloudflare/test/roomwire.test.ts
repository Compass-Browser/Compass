// Rooms' shared encodings and body readers (src/roomwire.ts), which must
// read what the Go server reads (server/rooms) and nothing more. No Worker:
// the module is bundled with esbuild (Node can't strip its parameter
// properties or resolve its extensionless imports) and imported.
//
//   node --test test/roomwire.test.ts

import assert from "node:assert/strict";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { after, before, test } from "node:test";
import { fileURLToPath, pathToFileURL } from "node:url";
import { build } from "esbuild";

let dir = "";
let w: any;

before(async () => {
  dir = mkdtempSync(join(tmpdir(), "roomwire-"));
  const out = join(dir, "roomwire.mjs");
  await build({
    entryPoints: [fileURLToPath(new URL("../src/roomwire.ts", import.meta.url))],
    bundle: true,
    format: "esm",
    platform: "neutral",
    outfile: out,
    logLevel: "silent",
  });
  w = await import(pathToFileURL(out).href);
});

after(() => rmSync(dir, { recursive: true, force: true }));

const bytes = (...b: number[]) => new Uint8Array(b);

function bodyOf(text: string): Request {
  return new Request("https://sync.example/", { method: "POST", body: text });
}

async function rejects(p: Promise<unknown>, cls: unknown, check?: (e: any) => void) {
  try {
    await p;
  } catch (e) {
    assert.ok(e instanceof (cls as any), `threw ${e}`);
    check?.(e);
    return;
  }
  assert.fail("didn't throw");
}

test("b64 is standard base64 with padding, also past one chunk", () => {
  assert.equal(w.b64(bytes()), "");
  assert.equal(w.b64(bytes(0xfb, 0xff)), "+/8=");
  const big = new Uint8Array(0x8000 * 2 + 5).map((_, i) => i * 7);
  assert.equal(w.b64(big), Buffer.from(big).toString("base64"));
});

test("decodeStd reads what Go's encoding/json reads for []byte", () => {
  assert.deepEqual(w.decodeStd("+/8="), bytes(0xfb, 0xff));
  assert.deepEqual(w.decodeStd(""), bytes());
  // Go's decoder skips \r and \n.
  assert.deepEqual(w.decodeStd("+/\r\n8="), bytes(0xfb, 0xff));
  // Unpadded, URL alphabet, stray padding or characters: not Go's.
  assert.equal(w.decodeStd("+/8"), null);
  assert.equal(w.decodeStd("-_8="), null);
  assert.equal(w.decodeStd("+/8=="), null);
  assert.equal(w.decodeStd("+/8 "), null);
  assert.equal(w.decodeStd("A==="), null);
});

test("rawURL is unpadded base64url", () => {
  assert.equal(w.rawURL(bytes(0xfb, 0xff)), "-_8");
  assert.equal(w.rawURL(new Uint8Array(16)), "AAAAAAAAAAAAAAAAAAAAAA");
});

test("decodeRawURL is strict: exact length, canonical, unpadded", () => {
  assert.deepEqual(w.decodeRawURL("-_8", 2), bytes(0xfb, 0xff));
  assert.equal(w.decodeRawURL("-_8", 3), null);
  assert.equal(w.decodeRawURL("-_8=", 2), null);
  assert.equal(w.decodeRawURL("+/8", 2), null);
  // Non-zero trailing bits: decodes, but isn't canonical (Go's Strict()).
  assert.equal(w.decodeRawURL("-_9", 2), null);
  assert.equal(w.decodeRawURL("", 0)?.length, 0);
});

test("validRoomID takes 16 bytes of canonical base64url only", () => {
  const id = w.rawURL(new Uint8Array(16).fill(0xab));
  assert.equal(id.length, 22);
  assert.ok(w.validRoomID(id));
  assert.ok(w.validRoomID("n4bQgYhMfWWaL-qgxVrQFQ"));
  assert.ok(!w.validRoomID(id.slice(1)));
  assert.ok(!w.validRoomID(id + "A"));
  assert.ok(!w.validRoomID(id + "=="));
  // 22 characters, but the last one's low bits aren't zero.
  assert.ok(!w.validRoomID("n4bQgYhMfWWaL-qgxVrQFR"));
  assert.ok(!w.validRoomID("n4bQgYhMfWWaL+qgxVrQFQ"));
});

test("newID makes distinct valid room IDs", () => {
  const ids = new Set<string>();
  for (let i = 0; i < 50; i++) {
    const id = w.newID();
    assert.ok(w.validRoomID(id), id);
    ids.add(id);
  }
  assert.equal(ids.size, 50);
  assert.match(w.newID(), w.INVITE_ID_RE);
});

test("sha256", async () => {
  assert.equal(
    Buffer.from(await w.sha256(new TextEncoder().encode("abc"))).toString("hex"),
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
  );
});

test("equalBytes", () => {
  assert.ok(w.equalBytes(bytes(1, 2, 3), bytes(1, 2, 3)));
  assert.ok(w.equalBytes(bytes(), bytes()));
  assert.ok(!w.equalBytes(bytes(1, 2, 3), bytes(1, 2, 4)));
  assert.ok(!w.equalBytes(bytes(1, 2), bytes(1, 2, 3)));
});

test("ID and hash patterns", () => {
  assert.match("a.b_c:d-9", w.RECORD_ID_RE);
  assert.doesNotMatch("a/b", w.RECORD_ID_RE);
  assert.doesNotMatch("x".repeat(129), w.RECORD_ID_RE);
  assert.match("f".repeat(64), w.SECRET_HASH_RE);
  assert.doesNotMatch("F".repeat(64), w.SECRET_HASH_RE);
  assert.doesNotMatch("f".repeat(63), w.CHAIN_ID_RE);
  assert.deepEqual(w.KINDS, ["space", "folder", "easel"]);
});

test("readJSONBody reads one object, as the Go server's decode()", async () => {
  assert.deepEqual(await w.readJSONBody(bodyOf('{"a":1}'), 100), { a: 1 });
  // null reads as an empty object.
  assert.deepEqual(await w.readJSONBody(bodyOf("null"), 100), {});
  assert.deepEqual(
    await w.readJSONBody(new Request("https://sync.example/", { method: "POST", body: "{}" }), 2),
    {},
  );
  await rejects(w.readJSONBody(bodyOf("[1]"), 100), w.Bad, (e) =>
    assert.equal(e.message, "invalid JSON: not an object"),
  );
  await rejects(w.readJSONBody(bodyOf('"x"'), 100), w.Bad);
  await rejects(w.readJSONBody(bodyOf("{"), 100), w.Bad, (e) =>
    assert.match(e.message, /^invalid JSON: /),
  );
  // An empty body isn't JSON.
  await rejects(w.readJSONBody(new Request("https://sync.example/"), 100), w.Bad);
});

test("readJSONBody answers 413 past the limit", async () => {
  await rejects(w.readJSONBody(bodyOf('{"a":"' + "x".repeat(100) + '"}'), 50), w.HttpError, (e) => {
    assert.equal(e.status, 413);
    assert.equal(e.code, "too_large");
  });
  // Exactly the limit is fine.
  const text = '{"a":"xx"}';
  assert.deepEqual(await w.readJSONBody(bodyOf(text), text.length), { a: "xx" });
});

test("field readers: absent or null is zero, another type is a 400", () => {
  const o = { s: "x", n: 7, b: true, z: null, f: 1.5, big: 2 ** 60, bytes: "+/8=", list: [{ a: 1 }, null] };
  assert.equal(w.fStr(o, "s"), "x");
  assert.equal(w.fStr(o, "z"), "");
  assert.equal(w.fStr(o, "missing"), "");
  assert.throws(() => w.fStr(o, "n"), (e: any) => e instanceof w.Bad && e.message === "invalid JSON: n must be a string");

  assert.equal(w.fInt(o, "n"), 7);
  assert.equal(w.fInt(o, "missing"), 0);
  assert.equal(w.fOptInt(o, "z"), null);
  assert.throws(() => w.fInt(o, "f"), w.Bad);
  assert.throws(() => w.fInt(o, "big"), w.Bad);
  assert.throws(() => w.fInt(o, "s"), w.Bad);

  assert.equal(w.fBool(o, "b"), true);
  assert.equal(w.fBool(o, "missing"), false);
  assert.throws(() => w.fBool(o, "n"), w.Bad);

  assert.deepEqual(w.fBytes(o, "bytes"), bytes(0xfb, 0xff));
  assert.equal(w.fBytes(o, "z"), null);
  assert.throws(() => w.fBytes(o, "n"), w.Bad);
  assert.throws(() => w.fBytes({ x: "-_8" }, "x"), w.Bad);

  assert.deepEqual(w.fObjects(o, "list"), [{ a: 1 }, {}]);
  assert.deepEqual(w.fObjects(o, "missing"), []);
  assert.throws(() => w.fObjects(o, "s"), (e: any) => e.message === "invalid JSON: s must be an array");
  assert.throws(() => w.fObjects({ x: [1] }, "x"), (e: any) => e.message === "invalid JSON: x must be an array of objects");
  assert.throws(() => w.fObjects({ x: [[]] }, "x"), w.Bad);
});

test("answers: errors, bad requests and no content", async () => {
  let r: Response = w.errorResponse(new w.HttpError(409, "stale_epoch", { epoch: 3 }));
  assert.equal(r.status, 409);
  assert.deepEqual(await r.json(), { error: "stale_epoch", epoch: 3 });

  r = w.errorResponse(new w.Bad("invalid JSON: x"));
  assert.equal(r.status, 400);
  assert.deepEqual(await r.json(), { error: "bad_request", detail: "invalid JSON: x" });

  // Anything else is a 500 that says nothing of the cause.
  const error = console.error;
  console.error = () => {};
  try {
    r = w.errorResponse(new Error("secret detail"));
  } finally {
    console.error = error;
  }
  assert.equal(r.status, 500);
  assert.deepEqual(await r.json(), { error: "unable to complete request" });
  assert.equal(r.headers.get("Cache-Control"), "no-store");

  r = w.noContent();
  assert.equal(r.status, 204);
  assert.equal(r.headers.get("Cache-Control"), "no-store");
  assert.equal(await r.text(), "");
});
