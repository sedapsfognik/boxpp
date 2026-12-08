# Applies one database's migrations (db/<resource>/migrations) with dbmate, as
# a one-off container on the environment's network. Runs again whenever a
# migration file changes; dbmate applies only the ones not applied yet. The
# apply fails with dbmate's output when a migration fails.

terraform {
  required_providers {
    docker = { source = "kreuzwerker/docker" }
  }
}

variable "name" {
  description = "The database's resource name, e.g. notes"
  type        = string
}

variable "prefix" {
  type = string
}

variable "network" {
  type = string
}

variable "url" {
  description = "dbmate URL of the database (the database module's migrations_url)"
  type        = string
  sensitive   = true
}

variable "migrations_dir" {
  description = "The database's migrations folder, as a path on the Docker host"
  type        = string
}

variable "image" {
  type    = string
  default = null
}

locals {
  image = coalesce(var.image, jsondecode(file("${path.module}/../../../images.json")).dbmate)
  files = sort(fileset(var.migrations_dir, "*.sql"))
  hash  = sha1(join(",", [for f in local.files : "${f}:${filesha1("${var.migrations_dir}/${f}")}"]))
}

resource "terraform_data" "migrations" {
  input = local.hash
}

resource "docker_image" "this" {
  name         = local.image
  keep_locally = true
}

resource "docker_container" "this" {
  name     = "${var.prefix}-migrate-${var.name}"
  image    = docker_image.this.image_id
  env      = ["DATABASE_URL=${var.url}"]
  command  = ["--migrations-dir", "/migrations", "--no-dump-schema", "--wait", "--wait-timeout", "120s", "up"]
  attach   = true # run to completion during the apply
  must_run = false
  logs     = true
  networks_advanced {
    name = var.network
  }
  volumes {
    host_path      = abspath(var.migrations_dir)
    container_path = "/migrations"
    read_only      = true
  }
  lifecycle {
    replace_triggered_by = [terraform_data.migrations]
    postcondition {
      condition     = self.exit_code == 0
      error_message = "migrations of '${var.name}' failed:\n${coalesce(self.container_logs, "(no output)")}"
    }
  }
}

output "applied" {
  description = "Depend on this to start after the migrations"
  value       = "${docker_container.this.id}:${local.hash}"
}

output "versions" {
  value = [for f in local.files : split("_", f)[0]]
}
