// Forms a declaration may take that a pattern for its common one misses.
#include "formatSamples.h"

namespace {
	const std::vector<formatSamples::sample> TYPESCRIPT = {
		{"service.ts", R"TEXT(export const enum Direction {
	Up,
}
export class UserService {
	constructor(
		private readonly users: UserRepository,
	) {}

	async findAll<T>(
		page: number,
	): Promise<User[]> {
		start(
			page,
		);
		return [];
	}

	private onClick = (event: Event) => {
		this.go(event);
	};

	static create = async () => {
		return 1;
	};

	protected handler: Handler = (event) => {
	};

	#typed: (event: Event) => void = (event) => {
	};

	private onDrag = async (
		event: Event,
	) => {
	};

	private label = (this.name);
}
)TEXT", "1-3 4-38 5-7 9-16 18-20 22-24 26-27 29-30 32-35",
			{{"Direction", "1-3"}, {"constructor", "5-7"}, {"findAll", "9-16"}, {"onClick", "18-20"}, {"create", "22-24"},
				{"handler", "26-27"}, {"typed", "29-30"}, {"onDrag", "32-35"}}},
	};

	const std::vector<formatSamples::sample> GENERIC = {
		{"Lists.java", R"TEXT(class Lists {
	public static <T> List<T> of(T a) {
		return x;
	}
	public <T extends Comparable<T>> T most(T a) {
	}
	@SafeVarargs
	private static <K, V> Map<K, ? extends V> pairs(K... a) {
	}
	<T> void put(T a) {
	}
	public <T> Lists(T a) {
	}
	int plain() {
		Lists.<String>of(a);
	}
}
)TEXT", "1-17 2-4 5-6 8-9 10-11 12-13 14-16",
			{{"of", "2-4"}, {"most", "5-6"}, {"pairs", "8-9"}, {"put", "10-11"}, {"plain", "14-16"}}},

		{"Most.kt", R"TEXT(fun <T : Comparable<T>> most(a: T): T {
	return a
}
)TEXT", "1-3", {{"most", "1-3"}}},
	};

	const std::vector<formatSamples::sample> SQL = {
		{"options.sql", R"TEXT(CREATE OR ALTER PROCEDURE dbo.third_one AS
BEGIN
  SELECT 3;
END;
CREATE PROC fourth_one AS
BEGIN
  SELECT 4;
END;
CREATE ALGORITHM=UNDEFINED DEFINER=`root`@`localhost` SQL SECURITY DEFINER VIEW `seven` AS select 1;
CREATE UNIQUE NONCLUSTERED INDEX eight ON one (id);
CREATE UNLOGGED TABLE nine (
  id int
);
CREATE CONSTRAINT TRIGGER ten AFTER INSERT ON one EXECUTE FUNCTION f();
CREATE DEFINER=`a`@`b` SQL SECURITY INVOKER PROCEDURE eleven()
BEGIN
  SELECT 5;
END;
)TEXT", "1-4 5-8 9 10 11-13 14 15-18",
			{{"third_one", "1-4"}, {"fourth_one", "5-8"}, {"seven", "9"}, {"eight", "10"}, {"nine", "11-13"}, {"ten", "14"},
				{"eleven", "15-18"}}},
	};

	const testGroup GROUP("formats", {
		{"members of a TypeScript class", [](testCase& test) { formatSamples::check(test, TYPESCRIPT); }},
		{"methods with types of their own", [](testCase& test) { formatSamples::check(test, GENERIC); }},
		{"options of an SQL create", [](testCase& test) { formatSamples::check(test, SQL); }},
	});
}
