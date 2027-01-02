// Planescape Torment Forever site: before/after sliders, gallery filters, one clip playing at a time,
// the pop-up player, mobile menu, YouTube covers. No dependencies.
(function () {
  'use strict';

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
  });

  /* ---------- gallery filters ---------- */
  var filters = document.querySelectorAll('.filters button');
  filters.forEach(function (btn) {
    btn.addEventListener('click', function () {
      filters.forEach(function (b) {
        b.classList.toggle('on', b === btn);
        b.setAttribute('aria-pressed', b === btn);
      });
      pauseAll(null);
      var cat = btn.dataset.cat;
      document.querySelectorAll('.gal .item').forEach(function (it) {
        it.classList.toggle('hide', cat !== 'all' && it.dataset.cat !== cat);
      });
    });
  });

  /* ---------- videos: one at a time, stopped when scrolled away ---------- */
  var players = [];
  function pauseAll(except) {
    players.forEach(function (p) {
      if (p !== except && !p.paused) p.pause();
    });
  }
  document.querySelectorAll('.player').forEach(function (wrap) {
    var el = wrap.querySelector('video');
    if (!el) return;
    players.push(el);
    var btn = wrap.querySelector('.playbtn');
    btn.addEventListener('click', function () { pauseAll(el); el.play().catch(function () {}); });
    wrap.querySelector('[data-act=pause]').addEventListener('click', function () { el.pause(); });
    el.addEventListener('pause', function () { wrap.classList.remove('playing'); });
    el.addEventListener('play', function () { wrap.classList.add('playing'); });
    if ('IntersectionObserver' in window) {
      new IntersectionObserver(function (entries) {
        if (!entries[entries.length - 1].isIntersecting && !el.paused) el.pause();
      }, { rootMargin: '200px' }).observe(el);
      /* data-autoplay: starts when it scrolls into view, until the visitor pauses it */
      if (wrap.hasAttribute('data-autoplay') && !reduceMotion) {
        var stopped = false;
        wrap.querySelector('[data-act=pause]').addEventListener('click', function () { stopped = true; });
        new IntersectionObserver(function (entries) {
          if (entries[entries.length - 1].isIntersecting && !stopped) el.play().catch(function () {});
        }, { threshold: 0.4 }).observe(el);
      }
    }
  });

  /* hero video autoplays (muted, loops); respect reduced motion */
  var hero = document.querySelector('.hero video');
  if (hero) {
    if (reduceMotion) { hero.removeAttribute('autoplay'); hero.pause(); }
    else hero.play().catch(function () {});
  }

  /* ---------- pop-up player ---------- */
  var modal = document.getElementById('modal');
  if (modal) {
    var mvid = modal.querySelector('video');
    var close = modal.querySelector('.x');
    var opener = null;
    var closeModal = function () {
      if (!modal.classList.contains('open')) return;
      mvid.pause(); mvid.removeAttribute('src'); mvid.load();
      modal.classList.remove('open');
      document.body.style.overflow = '';
      opener.focus();
    };
    document.querySelectorAll('[data-modal]').forEach(function (b) {
      b.addEventListener('click', function () {
        opener = b;
        mvid.src = b.dataset.modal;
        modal.querySelector('.cap').innerHTML = b.dataset.caption;
        modal.classList.add('open');
        document.body.style.overflow = 'hidden';
        close.focus();
        mvid.play().catch(function () {});
      });
    });
    modal.addEventListener('click', function (e) { if (e.target === modal) closeModal(); });
    close.addEventListener('click', closeModal);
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
      a.addEventListener('click', function () {
        nav.classList.remove('open');
        burger.setAttribute('aria-expanded', 'false');
      });
    });
  }

  // More menu: close it when the click goes elsewhere or Escape is pressed.
  var more = document.querySelector('header.site details.more');
  if (more) {
    document.addEventListener('click', function (e) {
      if (more.hasAttribute('open') && !more.contains(e.target)) more.removeAttribute('open');
    });
    document.addEventListener('keydown', function (e) {
      if (e.key === 'Escape') more.removeAttribute('open');
    });
    more.querySelectorAll('.moremenu a').forEach(function (a) {
      a.addEventListener('click', function () { more.removeAttribute('open'); });
    });
  }

  // Shorts: covers stay plain until clicked, then the player loads in place.
  document.addEventListener('click', function (e) {
    var s = e.target.closest ? e.target.closest('.short') : null;
    if (!s || s.dataset.loaded) return;
    s.dataset.loaded = '1';
    var f = document.createElement('iframe');
    f.src = 'https://www.youtube-nocookie.com/embed/' + s.dataset.vid + '?autoplay=1';
    f.title = s.dataset.title || 'YouTube short';
    f.allow = 'accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture';
    f.allowFullscreen = true;
    s.textContent = '';
    s.appendChild(f);
  });
})();
