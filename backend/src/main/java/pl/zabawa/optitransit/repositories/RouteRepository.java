package pl.zabawa.optitransit.repositories;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.stereotype.Repository;
import pl.zabawa.optitransit.models.entities.RouteEntity;

import java.util.Collection;
import java.util.List;

@Repository
public interface RouteRepository extends JpaRepository<RouteEntity, String> {

    List<RouteEntity> findByShortNameIn(Collection<String> shortNames);
}
