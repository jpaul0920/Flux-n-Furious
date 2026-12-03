/* Light / dark mode. Loaded in <head> so the saved theme is applied before the page is drawn. */
(function () {
    var KEY = 'fnf-theme';
    var root = document.documentElement;

    var saved = null;
    try { saved = localStorage.getItem(KEY); } catch (e) { /* storage blocked */ }
    root.setAttribute('data-theme', saved === 'light' ? 'light' : 'dark');

    document.addEventListener('DOMContentLoaded', function () {
        var btn = document.getElementById('themeToggle');
        if (!btn) return;

        function paint() {
            var light = root.getAttribute('data-theme') === 'light';
            btn.innerHTML = light ? '<i class="fas fa-moon"></i>' : '<i class="fas fa-sun"></i>';
            btn.title = light ? 'Switch to dark mode' : 'Switch to light mode';
            btn.setAttribute('aria-label', btn.title);
        }

        btn.addEventListener('click', function () {
            var next = root.getAttribute('data-theme') === 'light' ? 'dark' : 'light';
            root.classList.add('theme-anim');                       // short colour fade
            root.setAttribute('data-theme', next);
            try { localStorage.setItem(KEY, next); } catch (e) { /* ignore */ }
            paint();
            setTimeout(function () { root.classList.remove('theme-anim'); }, 450);
        });

        paint();
    });
})();
