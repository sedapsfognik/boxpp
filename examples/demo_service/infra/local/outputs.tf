output "endpoints" {
  description = "Where the service answers on this machine"
  value = {
    http_public = "http://localhost:${var.ports.http_public}"
    http_admin  = "http://localhost:${var.ports.http_admin}"
    websocket   = "ws://localhost:${var.ports.websocket}"
  }
}

output "database_ports" {
  description = "The databases' ports on this machine, for database tools (credentials: `terraform output -json settings`)"
  value = {
    notes_postgres = module.notes.host_port
    audit_mysql    = module.audit.host_port
    cache_redis    = module.cache.host_port
  }
}

output "rabbitmq_management" {
  value = module.bus.management_url
}

output "migrations" {
  description = "The migrations applied to each database"
  value = {
    notes = module.notes_migrations.versions
    audit = module.audit_migrations.versions
  }
}

output "settings" {
  description = "The settings the service runs with"
  value       = local.settings
  sensitive   = true
}
