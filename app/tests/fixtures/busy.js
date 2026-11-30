/** A module whose call takes its time: wait(ms) returns after that many milliseconds. */
export function wait(ms) {
  const until = Date.now() + ms;
  while (Date.now() < until);
  return ms;
}
