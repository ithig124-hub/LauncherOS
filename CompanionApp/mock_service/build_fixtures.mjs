import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { catalogue, edgeCatalogue } from './catalog.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const fixtures = path.join(here, 'fixtures');
const testFixtures = path.join(here, '..', 'test', 'fixtures');
fs.mkdirSync(fixtures, { recursive: true });
fs.mkdirSync(testFixtures, { recursive: true });

fs.writeFileSync(
  path.join(fixtures, 'catalogue.json'),
  `${JSON.stringify(catalogue, null, 2)}\n`,
);
fs.writeFileSync(
  path.join(testFixtures, 'edge_catalogue.json'),
  `${JSON.stringify(edgeCatalogue, null, 2)}\n`,
);

console.log(
  `Wrote ${catalogue.entries.length} approved entries and ${edgeCatalogue.entries.length - catalogue.entries.length} edge entries.`,
);
