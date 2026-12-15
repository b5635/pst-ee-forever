// PST:EE Forever site: sliders, gallery filters, lazy/solo video playback, modal player,
// reveal-on-scroll, hero embers, mobile nav. No dependencies.
(function () {
  'use strict';

  document.documentElement.classList.add('js');

  var reduceMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  /* ---------- before/after sliders ---------- */
  document.querySelectorAll('.ba').forEach(function (ba) {
    var top = ba.querySelector('.top');
    var handle = ba.querySelector('.handle');
    var range = ba.querySelector('input[type=range]');
    function set(pct) {
      pct = Math.max(0, Math.min(100, pct));
      top.style.width = pct + '%';
      handle.style.left = pct + '%';
      range.value = pct;
    }
    set(50);
    range.addEventListener('input', function () { set(parseFloat(range.value)); });
    // drag anywhere on the picture
    var dragging = false;
    function px(e) {
      var r = ba.getBoundingClientRect();
      var x = (e.touches ? e.touches[0].clientX : e.clientX) - r.left;
      set(x / r.width * 100);
    }
    ba.addEventListener('pointerdown', function (e) {
      if (e.target === range) return;
      dragging = true; px(e);
    });
    window.addEventListener('pointermove', function (e) { if (dragging) px(e); });
    window.addEventListener('pointerup', function () { dragging = false; });
  });

  /* ---------- gallery filters ---------- */
  var filters = document.querySelectorAll('.filters button');
  filters.forEach(function (btn) {
    btn.addEventListener('click', function () {
      filters.forEach(function (b) { b.classList.remove('on'); });
      btn.classList.add('on');
      var cat = btn.dataset.cat;
      document.querySelectorAll('.gal .item').forEach(function (it) {
        it.classList.toggle('hide', cat !== 'all' && it.dataset.cat !== cat);
      });
    });
  });

  /* ---------- videos: lazy, loop, only one at a time ---------- */
  var players = [];
  function pauseAll(except) {
    players.forEach(function (p) {
      if (p.el !== except && !p.el.paused) { p.el.pause(); p.wrap.classList.remove('playing'); }
    });
  }
  document.querySelectorAll('.player').forEach(function (wrap) {
    var el = wrap.querySelector('video');
    if (!el) return;
    var p = { el: el, wrap: wrap };
    players.push(p);
    var btn = wrap.querySelector('.playbtn');
    function toggle() {
      if (el.paused) { pauseAll(el); el.play(); wrap.classList.add('playing'); }
      else { el.pause(); wrap.classList.remove('playing'); }
    }
    if (btn) btn.addEventListener('click', toggle);
    wrap.querySelectorAll('.ctrl button').forEach(function (b) {
      b.addEventListener('click', function (e) {
        e.stopPropagation();
        if (b.dataset.act === 'pause') { el.pause(); wrap.classList.remove('playing'); }
        else toggle();
      });
    });
    el.addEventListener('pause', function () { wrap.classList.remove('playing'); });
    el.addEventListener('play', function () { wrap.classList.add('playing'); });
    // lazy: start when visible, pause when far away
    if ('IntersectionObserver' in window && !reduceMotion) {
      var io = new IntersectionObserver(function (entries) {
        entries.forEach(function (en) {
          if (en.isIntersecting) {
            if (el.dataset.autoplay !== undefined) { pauseAll(el); el.play().catch(function () {}); }
          } else if (!el.paused) { el.pause(); }
        });
      }, { rootMargin: '200px' });
      io.observe(el);
    }
  });

  /* hero video autoplays (muted, loops); respect reduced motion */
  var hero = document.querySelector('.hero video');
  if (hero) {
    if (reduceMotion) { hero.removeAttribute('autoplay'); hero.pause(); }
    else hero.play().catch(function () {});
  }

  /* ---------- modal ---------- */
  var modal = document.getElementById('modal');
  var mvid = modal ? modal.querySelector('video') : null;
  var mcap = modal ? modal.querySelector('.cap') : null;
  function openModal(src, caption) {
    if (!modal) return;
    pauseAll(null);
    mvid.src = src;
    mcap.innerHTML = caption;
    modal.classList.add('open');
    mvid.play().catch(function () {});
    document.body.style.overflow = 'hidden';
  }
  function closeModal() {
    if (!modal) return;
    mvid.pause(); mvid.removeAttribute('src'); mvid.load();
    modal.classList.remove('open');
    document.body.style.overflow = '';
  }
  document.querySelectorAll('[data-modal]').forEach(function (b) {
    b.addEventListener('click', function () { openModal(b.dataset.modal, b.dataset.caption || ''); });
  });
  if (modal) {
    modal.addEventListener('click', function (e) { if (e.target === modal) closeModal(); });
    var x = modal.querySelector('.x'); if (x) x.addEventListener('click', closeModal);
    document.addEventListener('keydown', function (e) { if (e.key === 'Escape') closeModal(); });
  }

  /* ---------- mobile nav ---------- */
  var burger = document.querySelector('.burger');
  var nav = document.querySelector('nav.main');
  if (burger && nav) {
    burger.addEventListener('click', function () {
      nav.classList.toggle('open');
      burger.setAttribute('aria-expanded', nav.classList.contains('open'));
    });
    nav.querySelectorAll('a').forEach(function (a) {
      a.addEventListener('click', function () { nav.classList.remove('open'); });
    });
  }

  // Shorts: covers stay plain until clicked, then the player loads in place.
  document.addEventListener('click', function (e) {
    var s = e.target.closest ? e.target.closest('.short') : null;
    if (!s || s.dataset.loaded) return;
    s.dataset.loaded = '1';
    var f = document.createElement('iframe');
    f.src = 'https://www.youtube.com/embed/' + s.dataset.vid + '?autoplay=1';
    f.title = s.dataset.title || 'YouTube short';
    f.allow = 'accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture';
    f.allowFullscreen = true;
    s.textContent = '';
    s.appendChild(f);
  });
})();