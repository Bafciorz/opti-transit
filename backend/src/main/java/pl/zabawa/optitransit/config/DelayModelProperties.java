package pl.zabawa.optitransit.config;

import lombok.Data;
import org.springframework.boot.context.properties.ConfigurationProperties;
import org.springframework.stereotype.Component;

@Data
@Component
@ConfigurationProperties(prefix = "ml.delay-model")
public class DelayModelProperties {

    private boolean enabled = true;
    private String path = "/app/models/delay_model.onnx";
    private int intraOpNumThreads = 0;
}
