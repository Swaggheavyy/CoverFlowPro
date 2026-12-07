/* test_web.h - 1.3.0: the Web tab's parsers and helpers, on samples cut from
 * real answers (DuckDuckGo, DuckDuckGo Lite, Bing web and images, Wallhaven)
 * and a small page. Included by test_core.c. */

static const char k_ddg_sample[] =
    "<div class=\"result results_links results_links_deep web-result \"><div class=\"links_main links_deep result__body\">"
    "<h2 class=\"result__title\"><a rel=\"nofollow\" class=\"result__a\" href=\"//duckduckgo.com/l/?uddg=https%3A%2F%2Fstore.brewology.com%2Fhomebrew.php&amp;rut=5cf2\">"
    "PS3 Homebrew - Brewology</a></h2>"
    "<a class=\"result__snippet\" href=\"//duckduckgo.com/l/?uddg=x\">For all your Gaming Needs <b>PS3</b> Store &amp; more</a></div></div>"
    "<div class=\"result result--ad\"><h2><a rel=\"nofollow\" class=\"result__a\" href=\"https://duckduckgo.com/y.js?ad_domain=x.com&amp;u3=1\">Ad</a></h2></div>"
    "<div class=\"result\"><h2 class=\"result__title\"><a rel=\"nofollow\" class=\"result__a\" href=\"//duckduckgo.com/l/?uddg=https%3A%2F%2Fpsx%2Dplace.com%2Fps3%2F&amp;rut=2\">PSX-Place</a></h2>"
    "<a class=\"result__snippet\" href=\"//x\">Emulators for PS3</a></div>";

static const char k_ddg_lite_sample[] =
    "<td><a rel=\"nofollow\" href=\"//duckduckgo.com/l/?uddg=https%3A%2F%2Fstore.brewology.com%2Fhomebrew.php&amp;rut=c4\" class='result-link'>PS3 Homebrew - Brewology</a></td>"
    "</tr><tr><td>&nbsp;&nbsp;&nbsp;</td><td class='result-snippet'>\n  For all your Gaming Needs <b>PS3</b> Store\n</td></tr>"
    "<td><a rel=\"nofollow\" href=\"//duckduckgo.com/l/?uddg=https%3A%2F%2Fen.wikipedia.org%2Fwiki%2FPS3\" class='result-link'>PlayStation 3</a></td>";

/* u=a1 + base64url("https://en.wikipedia.org/wiki/PlayStation_3") */
static const char k_bing_web_sample[] =
    "<li class=\"b_algo\" data-id iid=SERP.5322><div class=\"b_tpcn\"><a class=\"tilk\" href=\"https://www.bing.com/ck/a?!&amp;&amp;p=1&amp;u=a1aHR0cHM6Ly9lbi53aWtpcGVkaWEub3JnL3dpa2kvUGxheVN0YXRpb25fMw&amp;ntb=1\"><div>wiki</div></a></div>"
    "<h2><a target=\"_blank\" href=\"https://www.bing.com/ck/a?!&amp;&amp;p=2&amp;u=a1aHR0cHM6Ly9lbi53aWtpcGVkaWEub3JnL3dpa2kvUGxheVN0YXRpb25fMw&amp;ntb=1\" h=\"ID=SERP,1\">PlayStation 3 - Wikipedia</a></h2>"
    "<div class=\"b_caption\"><p class=\"b_lineclamp2\">The <strong>PlayStation 3</strong> is a home console</p></div></li>"
    "<li class=\"b_algo\"><h2><a href=\"https://rpcs3.net/\">RPCS3</a></h2><div class=\"b_caption\"><p>An open-source emulator</p></div></li>";

static const char k_bing_img_sample[] =
    "<li data-idx = 1><div class=\"imgpt\"><a aria-label=\"mountain lake\" role=\"link\" class=\"iusc\" style=\"height:180px\" "
    "m=\"{&quot;purl&quot;:&quot;https://wallhere.com/en/wallpaper/885484&quot;,&quot;murl&quot;:&quot;https://get.wallhere.com/photo/lake.jpg&quot;,"
    "&quot;turl&quot;:&quot;https://ts4.mm.bing.net/th?id=OIP.3K&amp;pid=15.1&quot;,&quot;t&quot;:&quot;Wallpaper : lake &amp; hills&quot;}\" "
    "href=\"/images/search?view=detailV2&amp;mediaurl=x&amp;exph=2548&amp;expw=4529&amp;q=lake\"><div class=\"img_cont\"></div></a>"
    "<div class=\"img_info hon\"><span class=\"nowrap\">4529&#215;2548</span></div></div></li>"
    "<li><a class=\"iusc\" m=\"{&quot;murl&quot;:&quot;https://x.org/a.png&quot;,&quot;turl&quot;:&quot;https://ts1.mm.bing.net/th?id=2&quot;,&quot;t&quot;:&quot;Old&quot;}\" href=\"/images/search?q=x\"></a>"
    "<div class=\"img_info hon\"><span class=\"nowrap\">1024&#215;768</span></div></li>";

static const char k_wallhaven_sample[] =
    "{\"data\":[{\"id\":\"pkp1vp\",\"url\":\"https:\\/\\/wallhaven.cc\\/w\\/pkp1vp\",\"category\":\"general\",\"dimension_x\":1920,\"dimension_y\":1080,"
    "\"resolution\":\"1920x1080\",\"file_type\":\"image\\/png\",\"colors\":[\"#424153\",\"#999999\"],"
    "\"path\":\"https:\\/\\/w.wallhaven.cc\\/full\\/pk\\/wallhaven-pkp1vp.png\",\"thumbs\":{\"large\":\"https:\\/\\/th.wallhaven.cc\\/lg\\/pk\\/pkp1vp.jpg\","
    "\"original\":\"https:\\/\\/th.wallhaven.cc\\/orig\\/pk\\/pkp1vp.jpg\",\"small\":\"https:\\/\\/th.wallhaven.cc\\/small\\/pk\\/pkp1vp.jpg\"}},"
    "{\"id\":\"l8zjry\",\"category\":\"anime\",\"dimension_x\":3840,\"dimension_y\":2160,\"path\":\"https:\\/\\/w.wallhaven.cc\\/full\\/l8\\/wallhaven-l8zjry.jpg\","
    "\"thumbs\":{\"large\":\"https:\\/\\/th.wallhaven.cc\\/lg\\/l8\\/l8zjry.jpg\"}}],\"meta\":{\"current_page\":1}}";

static const char k_page_sample[] =
    "<!DOCTYPE html><html><head><title>Test &amp; Page</title><style>p{}</style><script>var a='<p>no</p>';</script></head>"
    "<body><nav><a href=\"/menu\">Menu</a></nav><main><h1>Big Title</h1>"
    "<p>Hello <a href=\"/wiki/Other\">other page</a>, and   more text&nbsp;here.</p>"
    "<ul><li>One</li><li><a href=\"https://x.org/\">Two</a></li></ul>"
    "<img src=\"/img/pic.jpg\" alt=\"A picture\" width=\"640\" height=\"360\"><img src=\"/i/icon.gif\" width=\"16\">"
    "<h2>Sub</h2><p>caf\xC3\xA9 &#8211; end</p></main><footer><a href=\"/legal\">Legal</a></footer></body></html>";

static void test_web(void)
{
    static WebResult r[WEB_MAX_RESULTS];
    static WebImage im[WEB_MAX_IMAGES];
    char o[WEB_URL_MAX];
    int n, i, links_found = 0;
    WebDoc *d;
    printf("1.3.0: the Web tab\n");

    n = web_parse_ddg(k_ddg_sample, sizeof(k_ddg_sample) - 1, r, WEB_MAX_RESULTS);
    CHECK(n == 2);                                                     /* the ad is left out */
    CHECK_STR(r[0].url, "https://store.brewology.com/homebrew.php");
    CHECK_STR(r[0].title, "PS3 Homebrew - Brewology");
    CHECK_STR(r[0].host, "store.brewology.com");
    CHECK_STR(r[0].snippet, "For all your Gaming Needs PS3 Store & more");
    CHECK_STR(r[1].url, "https://psx-place.com/ps3/");

    n = web_parse_ddg_lite(k_ddg_lite_sample, sizeof(k_ddg_lite_sample) - 1, r, WEB_MAX_RESULTS);
    CHECK(n == 2);
    CHECK_STR(r[0].snippet, "For all your Gaming Needs PS3 Store");
    CHECK_STR(r[1].url, "https://en.wikipedia.org/wiki/PS3");

    n = web_parse_bing_web(k_bing_web_sample, sizeof(k_bing_web_sample) - 1, r, WEB_MAX_RESULTS);
    CHECK(n == 2);
    CHECK_STR(r[0].url, "https://en.wikipedia.org/wiki/PlayStation_3");      /* out of Bing's base64 redirect */
    CHECK_STR(r[0].title, "PlayStation 3 - Wikipedia");
    CHECK_STR(r[0].snippet, "The PlayStation 3 is a home console");
    CHECK_STR(r[1].url, "https://rpcs3.net/");

    n = web_parse_bing(k_bing_img_sample, sizeof(k_bing_img_sample) - 1, im, WEB_MAX_IMAGES);
    CHECK(n == 2);
    CHECK_STR(im[0].full, "https://get.wallhere.com/photo/lake.jpg");
    CHECK_STR(im[0].thumb, "https://ts4.mm.bing.net/th?id=OIP.3K&pid=15.1");
    CHECK_STR(im[0].title, "Wallpaper : lake & hills");
    CHECK_STR(im[0].site, "wallhere.com");
    CHECK(im[0].w == 4529 && im[0].h == 2548 && web_bg_ok(im[0].w, im[0].h));
    CHECK(im[1].w == 1024 && im[1].h == 768 && !web_bg_ok(im[1].w, im[1].h));   /* from the info line; 4:3 */

    n = web_parse_wallhaven(k_wallhaven_sample, sizeof(k_wallhaven_sample) - 1, im, WEB_MAX_IMAGES);
    CHECK(n == 2);
    CHECK_STR(im[0].full, "https://w.wallhaven.cc/full/pk/wallhaven-pkp1vp.png");
    CHECK_STR(im[0].thumb, "https://th.wallhaven.cc/lg/pk/pkp1vp.jpg");
    CHECK(im[0].w == 1920 && im[0].h == 1080);
    CHECK(im[1].w == 3840 && im[1].h == 2160 && web_bg_ok(im[1].w, im[1].h));

    /* backgrounds: 16:9 (4K DCI cropped), big enough */
    CHECK(web_bg_ok(1920, 1080) && web_bg_ok(1280, 720) && web_bg_ok(4096, 2160) && web_bg_ok(1366, 768));
    CHECK(!web_bg_ok(1920, 1200) && !web_bg_ok(1024, 576) && !web_bg_ok(1080, 1920) && !web_bg_ok(2560, 1080) && !web_bg_ok(0, 0));

    /* addresses */
    CHECK(web_url_resolve("https://a.com/x/y/z.html", "../b.html", o, sizeof(o)) == 0); CHECK_STR(o, "https://a.com/x/b.html");
    CHECK(web_url_resolve("https://a.com/x/y/", "/c?d=1", o, sizeof(o)) == 0); CHECK_STR(o, "https://a.com/c?d=1");
    CHECK(web_url_resolve("https://a.com/x", "//cdn.b.com/i.png", o, sizeof(o)) == 0); CHECK_STR(o, "https://cdn.b.com/i.png");
    CHECK(web_url_resolve("https://a.com/x/y/z", "q.png#top", o, sizeof(o)) == 0); CHECK_STR(o, "https://a.com/x/y/q.png");
    CHECK(web_url_resolve("https://a.com", "p", o, sizeof(o)) == 0); CHECK_STR(o, "https://a.com/p");
    CHECK(web_url_resolve("https://a.com/p?x=1", "?y=2", o, sizeof(o)) == 0); CHECK_STR(o, "https://a.com/p?y=2");
    CHECK(web_url_resolve("https://a.com/", "my file.jpg", o, sizeof(o)) == 0); CHECK_STR(o, "https://a.com/my%20file.jpg");
    CHECK(web_url_resolve("https://a.com/", "javascript:void(0)", o, sizeof(o)) != 0);
    CHECK(web_url_resolve("https://a.com/", "mailto:x@y.z", o, sizeof(o)) != 0);
    web_typed_url("youtube.com", o, sizeof(o)); CHECK_STR(o, "https://youtube.com/");
    web_typed_url("http://x.org/a", o, sizeof(o)); CHECK_STR(o, "http://x.org/a");
    web_typed_url("ps3 news", o, sizeof(o)); CHECK_STR(o, "");                 /* words: a search */
    web_typed_url("hello", o, sizeof(o)); CHECK_STR(o, "");
    web_query_encode("caf\xC3\xA9 & tea", o, sizeof(o)); CHECK_STR(o, "caf%C3%A9+%26+tea");
    web_url_host("https://www.example.com:8080/a", o, sizeof(o)); CHECK_STR(o, "example.com");
    {
        char e[64];
        sf_strlcpy(e, "a&amp;b &lt;c&gt; &#233;&#x41; &hellip;", sizeof(e));
        web_entities(e);
        CHECK_STR(e, "a&b <c> \xC3\xA9" "A \xE2\x80\xA6");
    }

    /* a page in reader form */
    d = web_parse_html(k_page_sample, sizeof(k_page_sample) - 1, "https://site.org/dir/page.html");
    CHECK(d != NULL);
    if (d) {
        CHECK_STR(d->title, "Test & Page");
        CHECK(d->nblocks >= 6 && d->block[0].kind == WB_H1);
        CHECK_STR(d->text + d->block[0].off, "Big Title");
        CHECK_STR(d->text + d->block[1].off, "Hello other page, and more text here.");
        CHECK(d->block[2].kind == WB_ITEM && d->block[3].kind == WB_ITEM);
        CHECK(d->npics == 1);                                          /* the 16 px gif is left out */
        CHECK_STR(d->str + d->pic[0].src, "https://site.org/img/pic.jpg");
        CHECK_STR(d->str + d->pic[0].alt, "A picture");
        CHECK(d->pic[0].w == 640 && d->pic[0].h == 360);
        for (i = 0; i < d->nlinks; i++) {
            const WebLink *l = &d->link[i];
            if (strcmp(d->str + l->href, "https://site.org/wiki/Other") == 0 && l->end - l->start == 10 &&
                memcmp(d->text + l->start, "other page", 10) == 0) links_found |= 1;
            if (strcmp(d->str + l->href, "https://x.org/") == 0) links_found |= 2;
            if (strstr(d->str + l->href, "menu") || strstr(d->str + l->href, "legal")) links_found |= 4;   /* nav / footer */
        }
        CHECK(links_found == 3);
        CHECK(strstr(d->text + d->block[d->nblocks - 1].off, "caf\xC3\xA9 \xE2\x80\x93 end") != NULL);
        for (i = 0; i < d->nblocks; i++) if (d->block[i].kind != WB_PIC) CHECK(strstr(d->text + d->block[i].off, "no</p>") == NULL);   /* no script */
        web_doc_free(d);
    }
    {   /* a Latin-1 page is turned into UTF-8 */
        static const char lat[] = "<p>Caf\xE9 cr\xE8me</p>";
        d = web_parse_html(lat, sizeof(lat) - 1, "http://a.b/");
        CHECK(d && d->nblocks == 1);
        if (d) { CHECK_STR(d->text + d->block[0].off, "Caf\xC3\xA9 cr\xC3\xA8me"); web_doc_free(d); }
    }
    {   /* a menu of many short links is left out of the reader */
        char big[4096];
        size_t k = 0;
        k += (size_t)snprintf(big + k, sizeof(big) - k, "<main><p>Intro text that matters.</p><ul>");
        for (i = 0; i < 10; i++) k += (size_t)snprintf(big + k, sizeof(big) - k, "<li><a href=\"/l%d\">Lang %d</a></li>", i, i);
        k += (size_t)snprintf(big + k, sizeof(big) - k, "</ul><p>The article.</p></main>");
        d = web_parse_html(big, k, "https://w.org/");
        CHECK(d && d->nblocks == 2);
        if (d) { CHECK_STR(d->text + d->block[1].off, "The article."); web_doc_free(d); }
    }

    /* picture sizes from the first bytes */
    {
        static const unsigned char png[24] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                                              0, 0, 0x07, 0x80, 0, 0, 0x04, 0x38 };
        static const unsigned char jpg[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 'J', 'F', 0xFF, 0xC0, 0x00, 0x11, 0x08,
                                             0x04, 0x38, 0x07, 0x80, 0x03, 0, 0, 0, 0 };
        int w, h;
        CHECK(cover_image_dims(png, sizeof(png), &w, &h) && w == 1920 && h == 1080);
        CHECK(cover_image_dims(jpg, sizeof(jpg), &w, &h) && w == 1920 && h == 1080);
        CHECK(!cover_image_dims((const unsigned char *)"GIF89a....", 10, &w, &h));
        {   /* 1.3.0: a CMYK JPEG (4 components) can't be decoded on the PS3 */
            unsigned char cmyk[sizeof(jpg)];
            memcpy(cmyk, jpg, sizeof(jpg));
            CHECK(!cover_image_cmyk(jpg, sizeof(jpg)));
            cmyk[17] = 4;
            CHECK(cover_image_cmyk(cmyk, sizeof(cmyk)) && cover_image_dims(cmyk, sizeof(cmyk), &w, &h) && w == 1920);
        }
    }
    /* installed games' store titles: names and cover look-ups */
    {
        static const char list[] =
            "BCAS20066 Uncharted 2: Among Thieves\nBCES00757 Uncharted 2: Among Thieves\nBCUS98123 Uncharted 2: Among Thieves\n"
            "BLES01535 PROTOTYPE 2\nBLUS30301 Split/Second\nBLES00734 Split/Second\n"
            "BLES01766 Tom Clancy's Splinter Cell Blacklist\nNPEB01379 Tom Clancy's Splinter Cell Blacklist [Demo]\n";
        char t[128], raw[160], disp[160], norm[128], alts[4][16];
        snprintf(t, sizeof(t), "[PROTOTYPE\xC2\xAE" "2]");
        scanner_tidy_title(t);
        snprintf(raw, sizeof(raw), "%s [NPEB00919]", t);
        title_clean(raw, disp, sizeof(disp));
        CHECK_STR(disp, "PROTOTYPE\xC2\xAE" "2");                  /* outer brackets gone */
        snprintf(t, sizeof(t), "Split/Second");
        scanner_tidy_title(t);
        snprintf(raw, sizeof(raw), "%s [NPEB00506]", t);
        title_clean(raw, disp, sizeof(disp));
        CHECK_STR(disp, "Split/Second");                           /* not "Second" */
        snprintf(t, sizeof(t), "Uncharted 2: Among Thieves 1.10");
        scanner_tidy_title(t);
        CHECK_STR(t, "Uncharted 2: Among Thieves");               /* the version goes */
        snprintf(t, sizeof(t), "Mortal Kombat vs. DC Universe");
        scanner_tidy_title(t);
        CHECK_STR(t, "Mortal Kombat vs. DC Universe");
        cover_title_norm("Tom Clancy's Splinter Cell\xC2\xAE Blacklist\xE2\x84\xA2 Digital", norm, sizeof(norm));
        CHECK_STR(norm, "tomclancyssplintercellblacklist");
        cover_title_norm("PROTOTYPE\xC2\xAE" "2", norm, sizeof(norm));
        CHECK_STR(norm, "prototype2");
        cover_title_norm("[PROTOTYPE 2]", norm, sizeof(norm));
        CHECK_STR(norm, "prototype2");
        n = cover_title_alts(list, sizeof(list) - 1, "NPUA80698", "Uncharted 2: Among Thieves", alts, 4);
        CHECK(n == 3 && strcmp(alts[0], "BCUS98123") == 0 && strcmp(alts[1], "BCES00757") == 0 && strcmp(alts[2], "BCAS20066") == 0);
        n = cover_title_alts(list, sizeof(list) - 1, "NPEB00506", "Split/Second", alts, 4);
        CHECK(n == 2 && strcmp(alts[0], "BLES00734") == 0);       /* a European game: Europe first */
        n = cover_title_alts(list, sizeof(list) - 1, "NPEB01379", "Tom Clancy's Splinter Cell Blacklist Digital", alts, 4);
        CHECK(n == 1 && strcmp(alts[0], "BLES01766") == 0);       /* not the demo */
    }
    /* PKGi starts like an installed game, by its folder name */
    {
        char cmd[128];
        CHECK(launch_build_app("NP00PKGI3", cmd, sizeof(cmd)) == 0);
        CHECK_STR(cmd, "/wait.ps3?xmb;/wait.ps3?2;/play.ps3?NP00PKGI3");
        CHECK(launch_build_app("np00pkgi3", cmd, sizeof(cmd)) != 0 && launch_build_app("SHORT", cmd, sizeof(cmd)) != 0);
    }
}
