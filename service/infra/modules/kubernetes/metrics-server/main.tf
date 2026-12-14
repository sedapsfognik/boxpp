# metrics-server: reads each pod's CPU and memory from the nodes, for the
# HorizontalPodAutoscaler (and `kubectl top`). DOKS doesn't install it; without
# it an HPA shows <unknown> and never scales.

terraform {
  required_providers {
    helm = { source = "hashicorp/helm" }
  }
}

variable "chart_version" {
  type    = string
  default = "3.12.2"
}

resource "helm_release" "this" {
  name       = "metrics-server"
  namespace  = "kube-system"
  repository = "https://kubernetes-sigs.github.io/metrics-server/"
  chart      = "metrics-server"
  version    = var.chart_version

  values = [yamlencode({
    args = ["--kubelet-preferred-address-types=InternalIP"]
  })]
}
