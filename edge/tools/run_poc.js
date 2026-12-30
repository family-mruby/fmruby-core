// run_poc.js - run one of the port's test programs to its end.
//
//   node edge/tools/run_poc.js <program.js> [--stop-clock]
'use strict';

const { EdgeHost } = require('./host.js');

async function main() {
  const file = process.argv[2];
  const stopClock = process.argv.includes('--stop-clock');
  const host = await EdgeHost.start(file, { stopClock });
  const code = await host.exited;
  console.log(`host: ${host.pumps} pumps, the longest ${host.longestPumpMs.toFixed(1)} ms` +
              (stopClock ? ', clock stopped in each' : ''));
  process.exit(code);
}

main().catch((e) => { console.error(e); process.exit(1); });
