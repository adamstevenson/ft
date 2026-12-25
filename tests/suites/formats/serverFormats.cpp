// What machines are built and set up from: what outline lists, and the lines def and show --around read.
#include "formatSamples.h"

const std::vector<formatSamples::sample> formatSamples::SERVERS = {
	{"nginx/site.conf", R"TEXT(# Don't stop.
upstream php {
	server unix:/run/php.sock;
}

server {
	listen 80;
	location ~ \.php$ {
		fastcgi_pass php;
	}
	location /static/ {
	}
})TEXT", "2-4 6-13 8-10 11-12", {{"php", "2-4"}, {"/static/", "11-12"}, {"server", "6-13"}}, {{"/fastcgi/", "8-10"}}},

	{".htaccess", R"TEXT(RewriteEngine On
<IfModule mod_php.c>
	<Files "a.php">
		Deny from all
	</Files>
</IfModule>
)TEXT", "2-6 3-5", {{"mod_php.c", "2-6"}, {"a.php", "3-5"}}},

	{"Dockerfile", R"TEXT(FROM node:22 AS build
RUN npm ci \
	&& npm test

FROM nginx
COPY --from=build /app /srv
CMD ["nginx"])TEXT", "1-3 5-7 7", {{"build", "1-3"}}},

	{"Makefile", R"TEXT(CXX ?= c++
.PHONY: all
all: build/app
build/app: main.o
	$(CXX) -o $@ $^

	strip $@
clean:
	rm -rf build)TEXT", "3 4-7 8-9", {{"build/app", "4-7"}, {"clean", "8-9"}, {"CXX", "1"}}},

	{"main.tf", R"TEXT(variable "region" {
  default = "eu"
}

resource "aws_instance" "web" {
  user_data = <<-EOF
    it's { open
  EOF
}

locals {
  size = 1
})TEXT", "1-3 5-9 11-13", {{"region", "1-3"}, {"web", "5-9"}, {"locals", "11-13"}, {"size", "12"}}},
};

const std::vector<formatSamples::trickySample> formatSamples::TRICKY_SERVERS = {
	{"apache2/site.conf", R"TEXT(RewriteEngine On

<IfModule mod_php.c>
	<Files "a>b">
		Deny from all
	</Files>
	Allow it
</IfModule>
)TEXT", {}, {{"/Deny/", "4-6"}, {"/Allow/", "3-8"}, {"/Rewrite/", "1-1"}}},
};

namespace {
	void servers(testCase& test) {
		formatSamples::check(test, formatSamples::SERVERS);
		formatSamples::check(test, formatSamples::TRICKY_SERVERS);
	}

	const testGroup GROUP("formats", {{"server settings", servers}});
}
