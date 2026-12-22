#include "whatgrew.h"

#include <cmath>
#include <cstdio>

namespace whatgrew {

bool turkish = false;

std::string text(const char* en, const char* tr) { return turkish ? tr : en; }

std::string size(int64_t bytes) {
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = static_cast<double>(bytes < 0 ? -bytes : bytes);
    int unit = 0;
    while (value >= 1000 && unit < 4) { value /= 1024; unit++; }
    char out[32];
    std::snprintf(out, sizeof out, unit > 0 && value < 10 ? "%.1f %s" : "%.0f %s", value, units[unit]);
    return out;
}

std::optional<int64_t> parse_size(const std::string& input) {
    size_t end = 0;
    double value = 0;
    try { value = std::stod(input, &end); } catch (const std::logic_error&) { return {}; }
    std::string unit;
    for (; end < input.size(); end++) if (input[end] != ' ') unit += static_cast<char>(input[end] | 32);
    if (unit.size() == 2 && unit[1] == 'b') unit.pop_back();
    double factor = 1;
    if (unit == "k") factor = 1024.0;
    else if (unit == "m") factor = 1024.0 * 1024;
    else if (unit == "g") factor = 1024.0 * 1024 * 1024;
    else if (!unit.empty() && unit != "b") return {};
    if (!std::isfinite(value) || value < 0 || value * factor > 1e15) return {};
    return static_cast<int64_t>(value * factor);
}

namespace {

struct Place { const char* part; const char* en; const char* tr; };

constexpr const char* pnpmEn = "Shared pnpm packages. Run \"pnpm store path\" in your project. If it points here, \"pnpm store prune\" removes unused packages.";
constexpr const char* pnpmTr = "Paylaşılan pnpm paketleri. Projende \"pnpm store path\" komutunu çalıştır. Sonuç burayı gösteriyorsa \"pnpm store prune\" kullanılmayan paketleri siler.";

// The first match wins. A part that ends with / also fits the folder itself.
const Place kPlaces[] = {
    {"/hiberfil.sys/", "Memory saved for hibernate. \"powercfg /h off\" as administrator removes it, and hibernate and fast startup with it.", "Hazırda bekletme için saklanan bellek. Yönetici olarak \"powercfg /h off\" onu kaldırır; hazırda bekletme ve hızlı başlatma da kapanır."},
    {"/pagefile.sys/", "Extra memory of Windows. It grows when programs need much memory. Leave it alone.", "Windows'un ek belleği. Programlar çok bellek isteyince büyür. Dokunma."},
    {"/swapfile.sys/", "Extra memory of Windows. Leave it alone.", "Windows'un ek belleği. Dokunma."},
    {"/$recycle.bin/", "The recycle bin. Empty it.", "Geri dönüşüm kutusu. Boşalt."},
    {"/system volume information/", "Restore points. Search for \"Create a restore point\" > Configure to give them less space.", "Geri yükleme noktaları. \"Geri yükleme noktası oluştur\" > Yapılandır ile daha az yer ver."},
    {"/windows.old/", "The Windows from before the last big update. Settings > System > Storage > Temporary files removes it. After that there is no way back to it.", "Son büyük güncellemeden önceki Windows. Ayarlar > Sistem > Depolama > Geçici dosyalar onu siler. Sonra geri dönüş yoktur."},
    {"/windows/winsxs/", "Parts of Windows. Never delete here by hand. As administrator: DISM /Online /Cleanup-Image /StartComponentCleanup", "Windows'un parçaları. Asla elle silme. Yönetici olarak: DISM /Online /Cleanup-Image /StartComponentCleanup"},
    {"/windows/softwaredistribution/", "Downloaded updates. Settings > System > Storage > Temporary files removes them.", "İndirilen güncellemeler. Ayarlar > Sistem > Depolama > Geçici dosyalar onları siler."},
    {"/windows/installer/", "Needed to repair and remove programs. Do not delete here. Remove programs you do not need instead.", "Programları onarmak ve kaldırmak için gerekli. Burada silme. Onun yerine gereksiz programları kaldır."},
    {"/windows/temp/", "Temporary files. Settings > System > Storage > Temporary files.", "Geçici dosyalar. Ayarlar > Sistem > Depolama > Geçici dosyalar."},
    {"/windows/memory.dmp/", "The record of a blue screen. You can delete it when nobody needs it to find the reason.", "Bir mavi ekranın kaydı. Nedenini aramak için gerekmiyorsa silebilirsin."},
    {"/windows/livekernelreports/", "Records of driver crashes. You can delete them. If they keep coming, a driver has a problem.", "Sürücü çökmelerinin kayıtları. Silebilirsin. Gelmeye devam ediyorsa bir sürücüde sorun var."},
    {"/appdata/local/crashdumps/", "Records of crashed programs. You can delete them.", "Çöken programların kayıtları. Silebilirsin."},
    {"/appdata/local/temp/", "Temporary files. Settings > System > Storage > Temporary files.", "Geçici dosyalar. Ayarlar > Sistem > Depolama > Geçici dosyalar."},
    {"/docker/wsl/", "Images and containers of Docker. \"docker system df\" shows them, \"docker system prune\" removes unused ones.", "Docker'ın imajları ve kapsayıcıları. \"docker system df\" gösterir, \"docker system prune\" kullanılmayanları siler."},
    {"/var/lib/docker/", "Images and containers of Docker. \"docker system df\" shows them, \"docker system prune\" removes unused ones.", "Docker'ın imajları ve kapsayıcıları. \"docker system df\" gösterir, \"docker system prune\" kullanılmayanları siler."},
    {"/ext4.vhdx/", "The disk of a Linux in WSL. It grows, but does not shrink by itself when you delete files inside.", "WSL içindeki bir Linux'un diski. Büyür, ama içinde dosya silince kendiliğinden küçülmez."},
    {"/var/log/journal/", "The system log. \"sudo journalctl --vacuum-size=200M\" keeps only the newest part.", "Sistem günlüğü. \"sudo journalctl --vacuum-size=200M\" yalnızca en yeni bölümü bırakır."},
    {"/var/log/", "Log files. Look at the end of the biggest one: something probably reports the same error again and again.", "Günlük dosyaları. En büyüğünün sonuna bak: büyük olasılıkla bir şey aynı hatayı sürekli yazıyor."},
    {"/var/cache/apt/", "Downloaded packages. \"sudo apt clean\" removes them.", "İndirilen paketler. \"sudo apt clean\" siler."},
    {"/var/lib/flatpak/", "Flatpak programs. \"flatpak uninstall --unused\" removes what no program needs.", "Flatpak programları. \"flatpak uninstall --unused\" gerekmeyenleri siler."},
    {"/appdata/local/pnpm/store/", pnpmEn, pnpmTr},
    {"/library/pnpm/store/", pnpmEn, pnpmTr},
    {"/.local/share/pnpm/store/", pnpmEn, pnpmTr},
    {"/.pnpm-store/", pnpmEn, pnpmTr},
    {"/node_modules/", "Packages of a project. You can delete them, \"npm install\" brings them back.", "Bir projenin paketleri. Silebilirsin, \"npm install\" geri getirir."},
    {"/npm-cache/", "Downloads of npm. \"npm cache clean --force\" removes them.", "npm'in indirdikleri. \"npm cache clean --force\" siler."},
    {"/.npm/", "Downloads of npm. \"npm cache clean --force\" removes them.", "npm'in indirdikleri. \"npm cache clean --force\" siler."},
    {"/pip/cache/", "Downloads of pip. \"pip cache purge\" removes them.", "pip'in indirdikleri. \"pip cache purge\" siler."},
    {"/.cache/pip/", "Downloads of pip. \"pip cache purge\" removes them.", "pip'in indirdikleri. \"pip cache purge\" siler."},
    {"/.nuget/packages/", "Downloads of .NET. \"dotnet nuget locals all --clear\" removes them.", ".NET'in indirdikleri. \"dotnet nuget locals all --clear\" siler."},
    {"/.gradle/", "Downloads of Gradle. Builds fetch them again after you delete the folder \"caches\".", "Gradle'ın indirdikleri. \"caches\" klasörünü silersen derlemeler yeniden indirir."},
    {"/go/pkg/mod/", "Downloads of Go. \"go clean -modcache\" removes them.", "Go'nun indirdikleri. \"go clean -modcache\" siler."},
    {"/.cache/huggingface/", "Downloaded AI models. Delete the ones you do not use.", "İndirilen yapay zeka modelleri. Kullanmadıklarını sil."},
    {"/.ollama/models/", "AI models. \"ollama list\" shows them, \"ollama rm NAME\" removes one.", "Yapay zeka modelleri. \"ollama list\" gösterir, \"ollama rm AD\" birini siler."},
    {"/steamapps/shadercache/", "Made by Steam for faster starts. Steam makes it again.", "Steam'in hızlı açılış için hazırladıkları. Steam yeniden oluşturur."},
    {"/steamapps/", "Games. Remove them in Steam, not here.", "Oyunlar. Burada değil, Steam'den kaldır."},
    {"/cache_data/", "Cache of a browser or an app. Clear it in the settings of that program.", "Bir tarayıcının ya da uygulamanın önbelleği. O programın ayarlarından temizle."},
    {"/service worker/cachestorage/", "Data that websites keep in the browser. Clear it in the settings of the browser.", "Sitelerin tarayıcıda sakladığı veriler. Tarayıcının ayarlarından temizle."},
    {"/.cache/", "Caches. Programs make them again.", "Önbellekler. Programlar yeniden oluşturur."},
};

} // namespace

std::string hint(const std::string& path) {
    std::string low;
    for (char c : path) low += c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    low += '/';
    for (const auto& place : kPlaces) if (low.find(place.part) != std::string::npos) return text(place.en, place.tr);
    return {};
}

} // namespace whatgrew
