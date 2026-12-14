import { readFile } from "node:fs/promises";

const bytes = await readFile(process.argv[2]);
const { instance } = await WebAssembly.instantiate(bytes);
const cases = Object.entries(instance.exports).filter(([name]) => name.startsWith("test_"));
if (!cases.length) throw new Error("No test functions exported");
for (const [name, test] of cases) {
  const failure = test();
  if (failure) throw new Error(`${name} failed at tests/unit/policy.c:${failure}`);
  console.log(`PASS ${name}`);
}
