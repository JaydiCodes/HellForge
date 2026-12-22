const artwork = document.querySelector('.artwork');
const tiles = Array.from(artwork.children);

for (let i = tiles.length; i < 9; i++) {
  artwork.appendChild(tiles[i % tiles.length].cloneNode(true));
}
