// Says how many pictures arrived and how long the page took.
window.addEventListener("load", function () {
  var imgs = document.querySelectorAll("img");
  var ok = 0;
  for (var i = 0; i < imgs.length; i++) if (imgs[i].naturalWidth > 0) ok++;
  var ms = Math.round(performance.now());
  document.getElementById("loaded").textContent = ok + " of " + imgs.length + " pictures, " + ms + " ms";
});
