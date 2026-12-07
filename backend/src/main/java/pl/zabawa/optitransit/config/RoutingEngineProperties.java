package pl.zabawa.optitransit.config;

import lombok.Data;
import org.springframework.boot.context.properties.ConfigurationProperties;
import org.springframework.stereotype.Component;

@Data
@Component
@ConfigurationProperties(prefix = "routing.engine")
public class RoutingEngineProperties {

    private String baseUrl = "http://localhost:8081";
    private int connectTimeoutMs = 2000;
    private int readTimeoutMs = 10000;
}
