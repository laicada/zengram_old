/*
This file is part of Zengram, a fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "zengram/zengram_cities.h"

#include <QtCore/QRegularExpression>

#include <algorithm>

namespace Zengram {
namespace {

// Old names of some zones (Europe/Kiev, Asia/Calcutta) are used on purpose:
// every version of the time zone database knows them.
const auto kCities = std::vector<City>{
	{ "Moscow", "Москва", "Europe/Moscow" },
	{ "Saint Petersburg", "Санкт-Петербург", "Europe/Moscow" },
	{ "Kazan", "Казань", "Europe/Moscow" },
	{ "Nizhny Novgorod", "Нижний Новгород", "Europe/Moscow" },
	{ "Rostov-on-Don", "Ростов-на-Дону", "Europe/Moscow" },
	{ "Krasnodar", "Краснодар", "Europe/Moscow" },
	{ "Voronezh", "Воронеж", "Europe/Moscow" },
	{ "Sochi", "Сочи", "Europe/Moscow" },
	{ "Tula", "Тула", "Europe/Moscow" },
	{ "Yaroslavl", "Ярославль", "Europe/Moscow" },
	{ "Ryazan", "Рязань", "Europe/Moscow" },
	{ "Tver", "Тверь", "Europe/Moscow" },
	{ "Bryansk", "Брянск", "Europe/Moscow" },
	{ "Kursk", "Курск", "Europe/Moscow" },
	{ "Belgorod", "Белгород", "Europe/Moscow" },
	{ "Oryol", "Орёл", "Europe/Moscow" },
	{ "Smolensk", "Смоленск", "Europe/Moscow" },
	{ "Lipetsk", "Липецк", "Europe/Moscow" },
	{ "Tambov", "Тамбов", "Europe/Moscow" },
	{ "Penza", "Пенза", "Europe/Moscow" },
	{ "Cheboksary", "Чебоксары", "Europe/Moscow" },
	{ "Kirov", "Киров", "Europe/Moscow" },
	{ "Murmansk", "Мурманск", "Europe/Moscow" },
	{ "Arkhangelsk", "Архангельск", "Europe/Moscow" },
	{ "Petrozavodsk", "Петрозаводск", "Europe/Moscow" },
	{ "Stavropol", "Ставрополь", "Europe/Moscow" },
	{ "Makhachkala", "Махачкала", "Europe/Moscow" },
	{ "Grozny", "Грозный", "Europe/Moscow" },
	{ "Volgograd", "Волгоград", "Europe/Moscow" },
	{ "Kaliningrad", "Калининград", "Europe/Kaliningrad" },
	{ "Samara", "Самара", "Europe/Samara" },
	{ "Izhevsk", "Ижевск", "Europe/Samara" },
	{ "Tolyatti", "Тольятти", "Europe/Samara" },
	{ "Saratov", "Саратов", "Europe/Saratov" },
	{ "Astrakhan", "Астрахань", "Europe/Astrakhan" },
	{ "Ulyanovsk", "Ульяновск", "Europe/Ulyanovsk" },
	{ "Yekaterinburg", "Екатеринбург", "Asia/Yekaterinburg" },
	{ "Chelyabinsk", "Челябинск", "Asia/Yekaterinburg" },
	{ "Perm", "Пермь", "Asia/Yekaterinburg" },
	{ "Ufa", "Уфа", "Asia/Yekaterinburg" },
	{ "Tyumen", "Тюмень", "Asia/Yekaterinburg" },
	{ "Orenburg", "Оренбург", "Asia/Yekaterinburg" },
	{ "Surgut", "Сургут", "Asia/Yekaterinburg" },
	{ "Omsk", "Омск", "Asia/Omsk" },
	{ "Novosibirsk", "Новосибирск", "Asia/Novosibirsk" },
	{ "Tomsk", "Томск", "Asia/Tomsk" },
	{ "Barnaul", "Барнаул", "Asia/Barnaul" },
	{ "Kemerovo", "Кемерово", "Asia/Novokuznetsk" },
	{ "Novokuznetsk", "Новокузнецк", "Asia/Novokuznetsk" },
	{ "Krasnoyarsk", "Красноярск", "Asia/Krasnoyarsk" },
	{ "Norilsk", "Норильск", "Asia/Krasnoyarsk" },
	{ "Irkutsk", "Иркутск", "Asia/Irkutsk" },
	{ "Ulan-Ude", "Улан-Удэ", "Asia/Irkutsk" },
	{ "Chita", "Чита", "Asia/Chita" },
	{ "Yakutsk", "Якутск", "Asia/Yakutsk" },
	{ "Blagoveshchensk", "Благовещенск", "Asia/Yakutsk" },
	{ "Vladivostok", "Владивосток", "Asia/Vladivostok" },
	{ "Khabarovsk", "Хабаровск", "Asia/Vladivostok" },
	{ "Yuzhno-Sakhalinsk", "Южно-Сахалинск", "Asia/Sakhalin" },
	{ "Magadan", "Магадан", "Asia/Magadan" },
	{ "Petropavlovsk-Kamchatsky", "Петропавловск-Камчатский", "Asia/Kamchatka" },
	{ "Kyiv", "Киев", "Europe/Kiev" },
	{ "Kharkiv", "Харьков", "Europe/Kiev" },
	{ "Odesa", "Одесса", "Europe/Kiev" },
	{ "Dnipro", "Днепр", "Europe/Kiev" },
	{ "Lviv", "Львов", "Europe/Kiev" },
	{ "Zaporizhzhia", "Запорожье", "Europe/Kiev" },
	{ "Vinnytsia", "Винница", "Europe/Kiev" },
	{ "Poltava", "Полтава", "Europe/Kiev" },
	{ "Chernihiv", "Чернигов", "Europe/Kiev" },
	{ "Mykolaiv", "Николаев", "Europe/Kiev" },
	{ "Ivano-Frankivsk", "Ивано-Франковск", "Europe/Kiev" },
	{ "Uzhhorod", "Ужгород", "Europe/Kiev" },
	{ "Simferopol", "Симферополь", "Europe/Simferopol" },
	{ "Sevastopol", "Севастополь", "Europe/Simferopol" },
	{ "Minsk", "Минск", "Europe/Minsk" },
	{ "Gomel", "Гомель", "Europe/Minsk" },
	{ "Brest", "Брест", "Europe/Minsk" },
	{ "Grodno", "Гродно", "Europe/Minsk" },
	{ "Vitebsk", "Витебск", "Europe/Minsk" },
	{ "Chisinau", "Кишинёв", "Europe/Chisinau" },
	{ "Tbilisi", "Тбилиси", "Asia/Tbilisi" },
	{ "Batumi", "Батуми", "Asia/Tbilisi" },
	{ "Yerevan", "Ереван", "Asia/Yerevan" },
	{ "Baku", "Баку", "Asia/Baku" },
	{ "Almaty", "Алматы", "Asia/Almaty" },
	{ "Astana", "Астана", "Asia/Almaty" },
	{ "Karaganda", "Караганда", "Asia/Almaty" },
	{ "Shymkent", "Шымкент", "Asia/Almaty" },
	{ "Aktobe", "Актобе", "Asia/Aqtobe" },
	{ "Tashkent", "Ташкент", "Asia/Tashkent" },
	{ "Samarkand", "Самарканд", "Asia/Tashkent" },
	{ "Bishkek", "Бишкек", "Asia/Bishkek" },
	{ "Dushanbe", "Душанбе", "Asia/Dushanbe" },
	{ "Ashgabat", "Ашхабад", "Asia/Ashgabat" },
	{ "London", "Лондон", "Europe/London" },
	{ "Manchester", "Манчестер", "Europe/London" },
	{ "Edinburgh", "Эдинбург", "Europe/London" },
	{ "Dublin", "Дублин", "Europe/Dublin" },
	{ "Lisbon", "Лиссабон", "Europe/Lisbon" },
	{ "Porto", "Порту", "Europe/Lisbon" },
	{ "Madrid", "Мадрид", "Europe/Madrid" },
	{ "Barcelona", "Барселона", "Europe/Madrid" },
	{ "Valencia", "Валенсия", "Europe/Madrid" },
	{ "Malaga", "Малага", "Europe/Madrid" },
	{ "Alicante", "Аликанте", "Europe/Madrid" },
	{ "Paris", "Париж", "Europe/Paris" },
	{ "Nice", "Ницца", "Europe/Paris" },
	{ "Lyon", "Лион", "Europe/Paris" },
	{ "Brussels", "Брюссель", "Europe/Brussels" },
	{ "Amsterdam", "Амстердам", "Europe/Amsterdam" },
	{ "Rotterdam", "Роттердам", "Europe/Amsterdam" },
	{ "Berlin", "Берлин", "Europe/Berlin" },
	{ "Munich", "Мюнхен", "Europe/Berlin" },
	{ "Hamburg", "Гамбург", "Europe/Berlin" },
	{ "Frankfurt", "Франкфурт", "Europe/Berlin" },
	{ "Cologne", "Кёльн", "Europe/Berlin" },
	{ "Dusseldorf", "Дюссельдорф", "Europe/Berlin" },
	{ "Stuttgart", "Штутгарт", "Europe/Berlin" },
	{ "Leipzig", "Лейпциг", "Europe/Berlin" },
	{ "Zurich", "Цюрих", "Europe/Zurich" },
	{ "Geneva", "Женева", "Europe/Zurich" },
	{ "Vienna", "Вена", "Europe/Vienna" },
	{ "Rome", "Рим", "Europe/Rome" },
	{ "Milan", "Милан", "Europe/Rome" },
	{ "Venice", "Венеция", "Europe/Rome" },
	{ "Prague", "Прага", "Europe/Prague" },
	{ "Brno", "Брно", "Europe/Prague" },
	{ "Bratislava", "Братислава", "Europe/Bratislava" },
	{ "Warsaw", "Варшава", "Europe/Warsaw" },
	{ "Krakow", "Краков", "Europe/Warsaw" },
	{ "Wroclaw", "Вроцлав", "Europe/Warsaw" },
	{ "Gdansk", "Гданьск", "Europe/Warsaw" },
	{ "Budapest", "Будапешт", "Europe/Budapest" },
	{ "Belgrade", "Белград", "Europe/Belgrade" },
	{ "Novi Sad", "Нови-Сад", "Europe/Belgrade" },
	{ "Zagreb", "Загреб", "Europe/Zagreb" },
	{ "Ljubljana", "Любляна", "Europe/Ljubljana" },
	{ "Podgorica", "Подгорица", "Europe/Podgorica" },
	{ "Budva", "Будва", "Europe/Podgorica" },
	{ "Sarajevo", "Сараево", "Europe/Sarajevo" },
	{ "Tirana", "Тирана", "Europe/Tirane" },
	{ "Sofia", "София", "Europe/Sofia" },
	{ "Varna", "Варна", "Europe/Sofia" },
	{ "Bucharest", "Бухарест", "Europe/Bucharest" },
	{ "Athens", "Афины", "Europe/Athens" },
	{ "Nicosia", "Никосия", "Asia/Nicosia" },
	{ "Limassol", "Лимасол", "Asia/Nicosia" },
	{ "Stockholm", "Стокгольм", "Europe/Stockholm" },
	{ "Oslo", "Осло", "Europe/Oslo" },
	{ "Copenhagen", "Копенгаген", "Europe/Copenhagen" },
	{ "Helsinki", "Хельсинки", "Europe/Helsinki" },
	{ "Tallinn", "Таллин", "Europe/Tallinn" },
	{ "Riga", "Рига", "Europe/Riga" },
	{ "Vilnius", "Вильнюс", "Europe/Vilnius" },
	{ "Reykjavik", "Рейкьявик", "Atlantic/Reykjavik" },
	{ "Istanbul", "Стамбул", "Europe/Istanbul" },
	{ "Ankara", "Анкара", "Europe/Istanbul" },
	{ "Antalya", "Анталья", "Europe/Istanbul" },
	{ "Izmir", "Измир", "Europe/Istanbul" },
	{ "Tel Aviv", "Тель-Авив", "Asia/Jerusalem" },
	{ "Jerusalem", "Иерусалим", "Asia/Jerusalem" },
	{ "Haifa", "Хайфа", "Asia/Jerusalem" },
	{ "Beirut", "Бейрут", "Asia/Beirut" },
	{ "Dubai", "Дубай", "Asia/Dubai" },
	{ "Abu Dhabi", "Абу-Даби", "Asia/Dubai" },
	{ "Riyadh", "Эр-Рияд", "Asia/Riyadh" },
	{ "Doha", "Доха", "Asia/Qatar" },
	{ "Tehran", "Тегеран", "Asia/Tehran" },
	{ "Cairo", "Каир", "Africa/Cairo" },
	{ "Hurghada", "Хургада", "Africa/Cairo" },
	{ "Sharm El Sheikh", "Шарм-эш-Шейх", "Africa/Cairo" },
	{ "Casablanca", "Касабланка", "Africa/Casablanca" },
	{ "Tunis", "Тунис", "Africa/Tunis" },
	{ "Lagos", "Лагос", "Africa/Lagos" },
	{ "Nairobi", "Найроби", "Africa/Nairobi" },
	{ "Cape Town", "Кейптаун", "Africa/Johannesburg" },
	{ "Johannesburg", "Йоханнесбург", "Africa/Johannesburg" },
	{ "Karachi", "Карачи", "Asia/Karachi" },
	{ "Delhi", "Дели", "Asia/Calcutta" },
	{ "Mumbai", "Мумбаи", "Asia/Calcutta" },
	{ "Goa", "Гоа", "Asia/Calcutta" },
	{ "Bangalore", "Бангалор", "Asia/Calcutta" },
	{ "Colombo", "Коломбо", "Asia/Colombo" },
	{ "Kathmandu", "Катманду", "Asia/Katmandu" },
	{ "Dhaka", "Дакка", "Asia/Dhaka" },
	{ "Male", "Мале", "Indian/Maldives" },
	{ "Bangkok", "Бангкок", "Asia/Bangkok" },
	{ "Phuket", "Пхукет", "Asia/Bangkok" },
	{ "Pattaya", "Паттайя", "Asia/Bangkok" },
	{ "Ho Chi Minh City", "Хошимин", "Asia/Saigon" },
	{ "Hanoi", "Ханой", "Asia/Saigon" },
	{ "Nha Trang", "Нячанг", "Asia/Saigon" },
	{ "Da Nang", "Дананг", "Asia/Saigon" },
	{ "Phnom Penh", "Пномпень", "Asia/Phnom_Penh" },
	{ "Jakarta", "Джакарта", "Asia/Jakarta" },
	{ "Bali", "Бали", "Asia/Makassar" },
	{ "Kuala Lumpur", "Куала-Лумпур", "Asia/Kuala_Lumpur" },
	{ "Singapore", "Сингапур", "Asia/Singapore" },
	{ "Manila", "Манила", "Asia/Manila" },
	{ "Hong Kong", "Гонконг", "Asia/Hong_Kong" },
	{ "Beijing", "Пекин", "Asia/Shanghai" },
	{ "Shanghai", "Шанхай", "Asia/Shanghai" },
	{ "Guangzhou", "Гуанчжоу", "Asia/Shanghai" },
	{ "Shenzhen", "Шэньчжэнь", "Asia/Shanghai" },
	{ "Taipei", "Тайбэй", "Asia/Taipei" },
	{ "Seoul", "Сеул", "Asia/Seoul" },
	{ "Busan", "Пусан", "Asia/Seoul" },
	{ "Tokyo", "Токио", "Asia/Tokyo" },
	{ "Osaka", "Осака", "Asia/Tokyo" },
	{ "Ulaanbaatar", "Улан-Батор", "Asia/Ulaanbaatar" },
	{ "Sydney", "Сидней", "Australia/Sydney" },
	{ "Canberra", "Канберра", "Australia/Sydney" },
	{ "Melbourne", "Мельбурн", "Australia/Melbourne" },
	{ "Brisbane", "Брисбен", "Australia/Brisbane" },
	{ "Perth", "Перт", "Australia/Perth" },
	{ "Auckland", "Окленд", "Pacific/Auckland" },
	{ "New York", "Нью-Йорк", "America/New_York" },
	{ "Washington", "Вашингтон", "America/New_York" },
	{ "Miami", "Майами", "America/New_York" },
	{ "Boston", "Бостон", "America/New_York" },
	{ "Philadelphia", "Филадельфия", "America/New_York" },
	{ "Atlanta", "Атланта", "America/New_York" },
	{ "Toronto", "Торонто", "America/Toronto" },
	{ "Montreal", "Монреаль", "America/Toronto" },
	{ "Ottawa", "Оттава", "America/Toronto" },
	{ "Chicago", "Чикаго", "America/Chicago" },
	{ "Houston", "Хьюстон", "America/Chicago" },
	{ "Dallas", "Даллас", "America/Chicago" },
	{ "Austin", "Остин", "America/Chicago" },
	{ "Denver", "Денвер", "America/Denver" },
	{ "Calgary", "Калгари", "America/Edmonton" },
	{ "Edmonton", "Эдмонтон", "America/Edmonton" },
	{ "Phoenix", "Финикс", "America/Phoenix" },
	{ "Los Angeles", "Лос-Анджелес", "America/Los_Angeles" },
	{ "San Francisco", "Сан-Франциско", "America/Los_Angeles" },
	{ "San Diego", "Сан-Диего", "America/Los_Angeles" },
	{ "Seattle", "Сиэтл", "America/Los_Angeles" },
	{ "Las Vegas", "Лас-Вегас", "America/Los_Angeles" },
	{ "Vancouver", "Ванкувер", "America/Vancouver" },
	{ "Anchorage", "Анкоридж", "America/Anchorage" },
	{ "Honolulu", "Гонолулу", "Pacific/Honolulu" },
	{ "Mexico City", "Мехико", "America/Mexico_City" },
	{ "Cancun", "Канкун", "America/Cancun" },
	{ "Havana", "Гавана", "America/Havana" },
	{ "Punta Cana", "Пунта-Кана", "America/Santo_Domingo" },
	{ "Santo Domingo", "Санто-Доминго", "America/Santo_Domingo" },
	{ "Panama", "Панама", "America/Panama" },
	{ "Bogota", "Богота", "America/Bogota" },
	{ "Lima", "Лима", "America/Lima" },
	{ "Santiago", "Сантьяго", "America/Santiago" },
	{ "Sao Paulo", "Сан-Паулу", "America/Sao_Paulo" },
	{ "Rio de Janeiro", "Рио-де-Жанейро", "America/Sao_Paulo" },
	{ "Buenos Aires", "Буэнос-Айрес", "America/Buenos_Aires" },
	{ "Montevideo", "Монтевидео", "America/Montevideo" },
};

constexpr auto kMaxOffset = 14 * 3600;

[[nodiscard]] QString Normalize(const QString &text) {
	return text.trimmed().toLower().replace(QChar(0x451), QChar(0x435));
}

[[nodiscard]] bool StartsAnyWord(const QString &name, const QString &query) {
	for (auto from = 0; from >= 0;) {
		const auto index = int(name.indexOf(query, from));
		if (index < 0) {
			return false;
		} else if (!index || !name[index - 1].isLetter()) {
			return true;
		}
		from = index + 1;
	}
	return false;
}

} // namespace

const std::vector<City> &Cities() {
	return kCities;
}

QTimeZone CityZone(const City &city) {
	return QTimeZone(QByteArray(city.zone));
}

std::vector<const City*> FindCities(const QString &query, int limit) {
	const auto text = Normalize(query);
	auto first = std::vector<const City*>();
	auto second = std::vector<const City*>();
	for (const auto &city : kCities) {
		const auto english = Normalize(QString::fromUtf8(city.english));
		const auto russian = Normalize(QString::fromUtf8(city.russian));
		if (english.startsWith(text) || russian.startsWith(text)) {
			first.push_back(&city);
		} else if (StartsAnyWord(english, text)
			|| StartsAnyWord(russian, text)) {
			second.push_back(&city);
		}
	}
	first.insert(first.end(), second.begin(), second.end());
	if (int(first.size()) > limit) {
		first.resize(limit);
	}
	return first;
}

const City *CityByName(const QString &english) {
	const auto name = english.toUtf8();
	const auto i = std::find_if(
		kCities.begin(),
		kCities.end(),
		[&](const City &city) { return name == city.english; });
	return (i != kCities.end()) ? &*i : nullptr;
}

std::optional<int> ParseOffset(const QString &text) {
	static const auto expression = QRegularExpression(
		u"^(utc|gmt)?\\s*([+\\-\\x{2212}])\\s*(\\d{1,2})(:([0-5]\\d))?$"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto match = expression.match(text.trimmed());
	if (!match.hasMatch()) {
		return std::nullopt;
	}
	const auto value = match.captured(3).toInt() * 3600
		+ match.captured(5).toInt() * 60;
	if (value > kMaxOffset) {
		return std::nullopt;
	}
	return (match.captured(2) == u"+"_q) ? value : -value;
}

QString FormatOffset(int seconds) {
	const auto minutes = std::abs(seconds) / 60;
	const auto rest = minutes % 60;
	return u"UTC"_q
		+ ((seconds < 0) ? '-' : '+')
		+ QString::number(minutes / 60)
		+ (rest ? u":%1"_q.arg(rest, 2, 10, QChar('0')) : QString());
}

} // namespace Zengram
