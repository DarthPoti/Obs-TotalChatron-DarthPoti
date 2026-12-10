/* TotalChatron by DarthPoti - prueba de dibujo con libobs real (Linux, xvfb)
 * Carga TotalChatron con mensajes de prueba (TOTALCHATRON_DEMO) o canales
 * reales (TOTALCHATRON_CANALES), mide la CPU por fotograma y guarda capturas.
 * uso: render_harness totalchatron.so data_totalchatron salida/ [segundos] */
#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <QGuiApplication>
#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdarg>
#include <ctime>
#include <vector>
#include <algorithm>

static void log_handler(int lvl, const char *fmt, va_list args, void *)
{
	char buf[4096];
	vsnprintf(buf, sizeof(buf), fmt, args);
	if (lvl <= LOG_WARNING || strstr(buf, "TotalChatron"))
		printf("%s\n", buf);
}

static double cpu_ms()
{
	struct timespec ts;
	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static gs_texrender_t *tr;
static gs_stagesurf_t *st;
static obs_source_t *src;
static uint32_t W = 560, H = 900; /* tamano de la fuente (segun el estilo) */

static void save_ppm(const char *path)
{
	uint8_t *data;
	uint32_t ls;
	if (!gs_stagesurface_map(st, &data, &ls))
		return;
	FILE *f = fopen(path, "wb");
	fprintf(f, "P6\n%u %u\n255\n", W, H);
	for (uint32_t y = 0; y < H; y++)
		for (uint32_t x = 0; x < W; x++) {
			uint8_t *px = data + y * ls + x * 4; /* premultiplicado sobre fondo de "juego" */
			float a = px[3] / 255.f;
			int g = 30 + (int)(y * 40 / H);
			uint8_t out[3] = {(uint8_t)std::min(255.f, px[0] + (1 - a) * g), (uint8_t)std::min(255.f, px[1] + (1 - a) * (g + 8)),
					  (uint8_t)std::min(255.f, px[2] + (1 - a) * (g + 25))};
			fwrite(out, 1, 3, f);
		}
	fclose(f);
	gs_stagesurface_unmap(st);
}

static double frame(const char *ppm)
{
	double t0 = cpu_ms();
	obs_enter_graphics();
	gs_texrender_reset(tr);
	if (gs_texrender_begin(tr, W, H)) {
		struct vec4 clear;
		vec4_zero(&clear);
		gs_clear(GS_CLEAR_COLOR, &clear, 0.f, 0);
		gs_ortho(0.f, (float)W, 0.f, (float)H, -100.f, 100.f);
		obs_source_video_render(src);
		gs_texrender_end(tr);
	}
	if (ppm)
		gs_stage_texture(st, gs_texrender_get_texture(tr));
	obs_leave_graphics();
	double used = cpu_ms() - t0;
	if (ppm) {
		obs_enter_graphics();
		save_ppm(ppm);
		obs_leave_graphics();
	}
	return used;
}

static void stats(const char *what, std::vector<double> &v)
{
	std::sort(v.begin(), v.end());
	double sum = 0;
	for (double d : v)
		sum += d;
	printf("CPU %s: media %.3f ms, p95 %.3f ms, max %.3f ms (%zu fotogramas)\n", what, v.empty() ? 0 : sum / v.size(),
	       v.empty() ? 0 : v[v.size() * 95 / 100], v.empty() ? 0 : v.back(), v.size());
	v.clear();
}

int main(int argc, char **argv)
{
	if (argc < 4) {
		fprintf(stderr, "uso: %s totalchatron.so data salida [segundos]\n", argv[0]);
		return 2;
	}
	int secs = argc > 4 ? atoi(argv[4]) : 12;
	setenv("QT_QPA_PLATFORM", "offscreen", 0);
	QGuiApplication app(argc, argv); /* OBS ya tiene una; aqui hace falta para las letras */
	base_set_log_handler(log_handler, nullptr);
	if (!obs_startup("es-ES", nullptr, nullptr))
		return 3;
	struct obs_video_info ovi = {};
	ovi.graphics_module = "libobs-opengl";
	ovi.fps_num = 60;
	ovi.fps_den = 1;
	ovi.base_width = ovi.output_width = 1920;
	ovi.base_height = ovi.output_height = 1080;
	ovi.output_format = VIDEO_FORMAT_NV12;
	ovi.colorspace = VIDEO_CS_709;
	ovi.range = VIDEO_RANGE_PARTIAL;
	ovi.scale_type = OBS_SCALE_BICUBIC;
	ovi.gpu_conversion = true;
	if (obs_reset_video(&ovi) != OBS_VIDEO_SUCCESS) {
		printf("sin video\n");
		return 4;
	}
	obs_module_t *m = nullptr;
	if (obs_open_module(&m, argv[1], argv[2]) != MODULE_SUCCESS || !obs_init_module(m)) {
		printf("no carga totalchatron\n");
		return 5;
	}
	obs_post_load_modules();
	void *so = dlopen(argv[1], RTLD_NOW | RTLD_NOLOAD);
	auto get_stats = (void (*)(void *, long *, double *))(so ? dlsym(so, "tc_chat_source_stats") : nullptr);
	auto from_obs = (void *(*)(obs_source_t *))(so ? dlsym(so, "tc_chat_source_from_obs") : nullptr);
	src = obs_source_create("totalchatron_chat", "TotalChatron · Chat", nullptr, nullptr);
	printf("fuente: %s (%ux%u)\n", src ? obs_source_get_name(src) : "NULA", obs_source_get_width(src),
	       obs_source_get_height(src));
	obs_set_output_source(0, src);
	if (src && obs_source_get_width(src)) {
		W = obs_source_get_width(src);
		H = obs_source_get_height(src);
	}
	obs_enter_graphics();
	tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	st = gs_stagesurface_create(W, H, GS_RGBA);
	obs_leave_graphics();

	std::vector<double> v;
	const int shot_every = getenv("TC_CAPTURA") ? atoi(getenv("TC_CAPTURA")) : 240;
	char path[1024];
	int shots = 0;
	uint64_t start = os_gettime_ns();
	for (int i = 0; (os_gettime_ns() - start) / 1e9 < secs; i++) {
		app.processEvents();
		const char *shot = nullptr;
		if (i > 0 && i % shot_every == 0 && shots < 4) {
			snprintf(path, sizeof(path), "%s/captura-%d.ppm", argv[3], ++shots);
			shot = path;
		}
		double ms = frame(shot);
		if (!shot)
			v.push_back(ms);
		os_sleep_ms(16);
	}
	stats("por fotograma (dibujo)", v);
	if (get_stats && from_obs) {
		long n = 0;
		double ms = 0;
		get_stats(from_obs(src), &n, &ms);
		printf("Tarjetas dibujadas: %ld, %.2f ms de CPU de media cada una (hilo aparte)\n", n, n ? ms / n : 0.0);
	}
	uint64_t t0 = os_gettime_ns();
	obs_set_output_source(0, nullptr);
	obs_source_release(src);
	printf("Quitar la fuente: %.1f ms\n", (os_gettime_ns() - t0) / 1e6);
	obs_enter_graphics();
	gs_texrender_destroy(tr);
	gs_stagesurface_destroy(st);
	obs_leave_graphics();
	obs_shutdown();
	return 0;
}
